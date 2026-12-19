/*
 * PowerControlHub
 * Copyright (C) 2025 Simon Carter (s1cart3r@gmail.com)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
#include "Local.h"

#if defined(SD_CARD_SUPPORT)

#include "SDCardConfigLoader.h"
#include "ConfigManager.h"
#include "SystemFunctions.h"
#include <string.h>

static constexpr const char SD_CONFIG_INVALID_PARAMETER[] = "Invalid parameter";

namespace
{
    class ConfigFileWriter
    {
    public:
        explicit ConfigFileWriter(FsFile* file)
            : _file(file),
              _failed(file == nullptr)
        {
        }

        ConfigFileWriter* operator->()
        {
            return this;
        }

        template <typename T>
        void print(const T& value)
        {
            if (_failed)
            {
                return;
            }

            _file->print(value);
            _failed = _file->getWriteError();
        }

        template <typename T>
        void println(const T& value)
        {
            if (_failed)
            {
                return;
            }

            _file->println(value);
            _failed = _file->getWriteError();
        }

        void println()
        {
            if (_failed)
            {
                return;
            }

            _file->println();
            _failed = _file->getWriteError();
        }

        bool hasError() const
        {
            return _failed;
        }

    private:
        FsFile* _file;
        bool _failed;
    };
}

SdCardConfigLoader::SdCardConfigLoader(SerialCommandManager* computerSerial,
                                       ConfigController* configController,
                                       RelayController* relayController)
    : _computerSerial(computerSerial),
      _configController(configController),
      _relayController(relayController),
      _sdConfigPresent(false)
{
}

bool SdCardConfigLoader::checkSdCard()
{
    MicroSdDriver& sdDriver = MicroSdDriver::getInstance();
    return sdDriver.getInitState() == MicroSdInitState::Initialized && sdDriver.isCardPresent(true);
}

bool SdCardConfigLoader::configFileExists()
{
    MicroSdDriver& sdDriver = MicroSdDriver::getInstance();
    return sdDriver.fileExists(SD_CONFIG_FILENAME);
}

bool SdCardConfigLoader::applyConfigCommand(const char* line)
{
    // Skip empty lines and comments
    if (line == nullptr || line[0] == '\0' || line[0] == '#' || line[0] == '\r' || line[0] == '\n')
    {
        return true;
    }

    // Create a mutable copy for parsing
    char buffer[SD_CONFIG_MAX_LINE_LENGTH];
    strncpy(buffer, line, sizeof(buffer) - 1);
    buffer[sizeof(buffer) - 1] = '\0';

    // Trim whitespace and newlines
    char* end = buffer + strlen(buffer) - 1;
    while (end >= buffer && (*end == '\r' || *end == '\n' || *end == ' ' || *end == '\t'))
    {
        *end = '\0';
        end--;
    }

    if (buffer[0] == '\0')
    {
        return true;
    }

    // Parse command using SerialCommandManager's parser
    // Format: "CMD:param1=value1;param2=value2"
    char* colonPos = strchr(buffer, ':');
    char command[8] = {0};
    
    if (colonPos != nullptr)
    {
        size_t cmdLen = colonPos - buffer;
        if (cmdLen >= sizeof(command))
        {
            logError("Command too long", line);
            return false;
        }
        strncpy(command, buffer, cmdLen);
        command[cmdLen] = '\0';
    }
    else
    {
        // No colon means command with no params (like C0, C1, C2)
        strncpy(command, buffer, sizeof(command) - 1);
    }

    // Parse parameters manually since we're simulating command input
    const char* paramsStr = colonPos ? (colonPos + 1) : "";
    
    // Use the computer serial's command parser to validate and route the command
    // We'll construct a synthetic command and feed it through the handler chain
    
    // Parse parameters into key-value pairs
    StringKeyValue params[10];
    uint8_t paramCount = 0;
    
    if (paramsStr && *paramsStr)
    {
        char paramBuffer[SD_CONFIG_MAX_LINE_LENGTH];
        strncpy(paramBuffer, paramsStr, sizeof(paramBuffer) - 1);
        paramBuffer[sizeof(paramBuffer) - 1] = '\0';
        
        // Parse semicolon-separated parameters
        char* savePtr1 = nullptr;
        char* param = strtok_r(paramBuffer, ";", &savePtr1);
        
        while (param && paramCount < 10)
        {
            // Each param can be "key=value" or just "value"
            char* equalPos = strchr(param, '=');
            if (equalPos)
            {
                *equalPos = '\0';
                strncpy(params[paramCount].key, param, sizeof(params[paramCount].key) - 1);
                params[paramCount].key[sizeof(params[paramCount].key) - 1] = '\0';
                strncpy(params[paramCount].value, equalPos + 1, sizeof(params[paramCount].value) - 1);
                params[paramCount].value[sizeof(params[paramCount].value) - 1] = '\0';
            }
            else
            {
                // For commands like C13:SSID, the whole thing after : is the value
                // with an implied key (often "v" or empty)
                params[paramCount].key[0] = '\0';
                strncpy(params[paramCount].value, param, sizeof(params[paramCount].value) - 1);
                params[paramCount].value[sizeof(params[paramCount].value) - 1] = '\0';
            }
            paramCount++;
            param = strtok_r(nullptr, ";", &savePtr1);
        }
    }

    // Route command through the appropriate controller, using commandMatches for
    // consistent comparison (guards against prefix ambiguity e.g. R1 vs R10/R11).

    // ── Relay config commands (R6–R11) ───────────────────────────────────────
    if (SystemFunctions::commandMatches(command, RelayRename) && colonPos != nullptr)
    {
        char* paramStart = colonPos + 1;
        char* equalPos = strchr(paramStart, '=');
        if (equalPos == nullptr)
        {
            logError(SD_CONFIG_INVALID_PARAMETER, line);
            return false;
        }

        *equalPos = '\0';

        uint8_t idx;
        if (!SystemFunctions::parseUnsigned<uint8_t>(paramStart, idx))
        {
            logError(SD_CONFIG_INVALID_PARAMETER, line);
            return false;
        }

        const char* relayName = equalPos + 1;
        int pipeIdx = SystemFunctions::indexOf(relayName, '|', 0);
        char shortName[ConfigShortRelayNameLength] = "";
        char longName[ConfigLongRelayNameLength] = "";

        if (pipeIdx >= 0)
        {
            SystemFunctions::substr(shortName, sizeof(shortName), relayName, 0, pipeIdx);
            SystemFunctions::substr(longName, sizeof(longName), relayName, pipeIdx + 1);
        }
        else
        {
            strncpy(shortName, relayName, sizeof(shortName) - 1);
        }

        RelayResult rr = _relayController->renameRelay(idx, shortName, longName);
        if (rr != RelayResult::Success)
        {
            char errorMsg[64];
            snprintf(errorMsg, sizeof(errorMsg), "Command failed: %s (result=%d)", command, static_cast<uint8_t>(rr));
            logError(errorMsg, line);
            return false;
        }
        return true;
    }
    else if (SystemFunctions::commandMatches(command, RelaySetButtonColor) && paramCount >= 1)
    {
        uint8_t relayIndex;
        uint8_t color;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].key, relayIndex) ||
            !SystemFunctions::parseUnsigned<uint8_t>(params[0].value, color))
        {
            logError(SD_CONFIG_INVALID_PARAMETER, line);
            return false;
        }

        RelayResult rr = _relayController->setButtonColor(relayIndex, color);
        if (rr != RelayResult::Success)
        {
            char errorMsg[64];
            snprintf(errorMsg, sizeof(errorMsg), "Command failed: %s (result=%d)", command, static_cast<uint8_t>(rr));
            logError(errorMsg, line);
            return false;
        }
        return true;
    }
    else if (SystemFunctions::commandMatches(command, RelaySetDefaultState) && paramCount >= 1)
    {
        uint8_t relayIndex;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].key, relayIndex))
        {
            logError(SD_CONFIG_INVALID_PARAMETER, line);
            return false;
        }

        bool state = SystemFunctions::parseBooleanValue(params[0].value);

        RelayResult rr = _relayController->setRelayDefaultState(relayIndex, state);
        if (rr != RelayResult::Success)
        {
            char errorMsg[64];
            snprintf(errorMsg, sizeof(errorMsg), "Command failed: %s (result=%d)", command, static_cast<uint8_t>(rr));
            logError(errorMsg, line);
            return false;
        }
        return true;
    }
    else if (SystemFunctions::commandMatches(command, RelayLink) && paramCount >= 1)
    {
        uint8_t relay1;
        uint8_t relay2;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].key, relay1) ||
            !SystemFunctions::parseUnsigned<uint8_t>(params[0].value, relay2))
        {
            logError(SD_CONFIG_INVALID_PARAMETER, line);
            return false;
        }

        RelayResult rr;
        if (relay2 == DefaultValue)
        {
            rr = _relayController->unlinkRelay(relay1);
        }
        else
        {
            rr = _relayController->linkRelays(relay1, relay2);
        }

        if (rr != RelayResult::Success)
        {
            char errorMsg[64];
            snprintf(errorMsg, sizeof(errorMsg), "Command failed: %s (result=%d)", command, static_cast<uint8_t>(rr));
            logError(errorMsg, line);
            return false;
        }
        return true;
    }
    else if (SystemFunctions::commandMatches(command, RelaySetActionType) && paramCount >= 1)
    {
        uint8_t relayIndex;
        uint8_t actionType;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].key, relayIndex) ||
            !SystemFunctions::parseUnsigned<uint8_t>(params[0].value, actionType))
        {
            logError(SD_CONFIG_INVALID_PARAMETER, line);
            return false;
        }

        RelayResult rr = _relayController->setRelayActionType(relayIndex, static_cast<RelayActionType>(actionType));
        if (rr != RelayResult::Success)
        {
            char errorMsg[64];
            snprintf(errorMsg, sizeof(errorMsg), "Command failed: %s (result=%d)", command, static_cast<uint8_t>(rr));
            logError(errorMsg, line);
            return false;
        }
        return true;
    }
    else if (SystemFunctions::commandMatches(command, RelaySetPin) && paramCount >= 1)
    {
        uint8_t relayIndex;
        uint8_t pin;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].key, relayIndex) ||
            !SystemFunctions::parseUnsigned<uint8_t>(params[0].value, pin))
        {
            logError(SD_CONFIG_INVALID_PARAMETER, line);
            return false;
        }

        RelayResult rr = _relayController->setRelayPin(relayIndex, pin);
        if (rr != RelayResult::Success)
        {
            char errorMsg[64];
            snprintf(errorMsg, sizeof(errorMsg), "Command failed: %s (result=%d)", command, static_cast<uint8_t>(rr));
            logError(errorMsg, line);
            return false;
        }
        return true;
    }

    // ── Device / network config commands (C-series) ──────────────────────────
    ConfigResult result = ConfigResult::InvalidCommand;

    if (SystemFunctions::commandMatches(command, ConfigRename) && colonPos != nullptr && *(colonPos + 1) != '\0')
    {
        result = _configController->rename(colonPos + 1);
    }
    else if (SystemFunctions::commandMatches(command, ConfigMapHomeButton) && paramCount >= 1)
    {
        uint8_t button;
        uint8_t relay;
        if (SystemFunctions::parseUnsigned<uint8_t>(params[0].key, button) &&
            SystemFunctions::parseUnsigned<uint8_t>(params[0].value, relay))
        {
            result = _configController->mapHomeButton(button, relay);
        }
        else
        {
            result = ConfigResult::InvalidParameter;
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigBoatType) && paramCount >= 1)
    {
        uint8_t boatType = 0;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].value, boatType))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setLocationType(boatType);
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigSoundStartDelay) && paramCount >= 1)
    {
        uint16_t delay = 0;
        if (!SystemFunctions::parseUnsigned<uint16_t>(params[0].value, delay))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setsoundDelayStart(delay);
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigBluetoothEnable) && paramCount >= 1)
    {
        uint8_t enabled = 0;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].value, enabled))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setBluetoothEnabled(enabled != 0);
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigWifiEnable) && paramCount >= 1)
    {
        uint8_t enabled = 0;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].value, enabled))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setWifiEnabled(enabled != 0);
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigWifiMode) && paramCount >= 1)
    {
        uint8_t mode = 0;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].value, mode))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setWifiAccessMode(static_cast<WifiMode>(mode));
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigWifiSSID) && colonPos != nullptr)
    {
        result = _configController->setWifiSsid(colonPos + 1);
    }
    else if (SystemFunctions::commandMatches(command, ConfigWifiPassword) && colonPos != nullptr)
    {
        result = _configController->setWifiPassword(colonPos + 1);
    }
    else if (SystemFunctions::commandMatches(command, ConfigWifiPort) && paramCount >= 1)
    {
        uint16_t port = 0;
        if (!SystemFunctions::parseUnsigned<uint16_t>(params[0].value, port))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setWifiPort(port);
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigWifiApIpAddress) && colonPos != nullptr)
    {
        result = _configController->setWifiIpAddress(colonPos + 1);
    }
    else if (SystemFunctions::commandMatches(command, ConfigTimeZoneOffset) && paramCount >= 1)
    {
        int8_t offset = 0;
        if (!SystemFunctions::parseSigned<int8_t>(params[0].value, offset))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setTimezoneOffset(offset);
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigMmsi) && colonPos != nullptr)
    {
        result = _configController->setMmsi(colonPos + 1);
    }
    else if (SystemFunctions::commandMatches(command, ConfigCallSign))
    {
        result = _configController->setCallSign(colonPos != nullptr && *(colonPos + 1) != '\0' ? colonPos + 1 : "");
    }
    else if (SystemFunctions::commandMatches(command, ConfigHomePort))
    {
        result = _configController->setHomePort(colonPos != nullptr && *(colonPos + 1) != '\0' ? colonPos + 1 : "");
    }
    else if (SystemFunctions::commandMatches(command, ConfigLedColor) && paramCount >= 5)
    {
        uint8_t type = 0, colorSet = 0, r = 0, g = 0, b = 0;

        for (uint8_t i = 0; i < paramCount; i++)
        {
            if (strcmp(params[i].key, "t") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, type))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "c") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, colorSet))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "r") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, r))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "g") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, g))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "b") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, b))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
        }

        result = _configController->setLedColor(type, colorSet, r, g, b);
    }
    else if (SystemFunctions::commandMatches(command, ConfigLedBrightness) && paramCount >= 2)
    {
        uint8_t type = 0, brightness = 0;

        for (uint8_t i = 0; i < paramCount; i++)
        {
            if (strcmp(params[i].key, "t") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, type))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "b") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, brightness))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
        }

        result = _configController->setLedBrightness(type, brightness);
    }
    else if (SystemFunctions::commandMatches(command, ConfigLedAutoSwitch) && paramCount >= 1)
    {
        uint8_t enabled = 0;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].value, enabled))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setLedAutoSwitch(enabled != 0);
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigLedEnable) && paramCount >= 3)
    {
        uint8_t gps = 0, warning = 0, system = 0;

        for (uint8_t i = 0; i < paramCount; i++)
        {
            if (strcmp(params[i].key, "g") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, gps))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "w") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, warning))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "s") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, system))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
        }

        result = _configController->setLedEnableStates(gps != 0, warning != 0, system != 0);
    }
    else if (SystemFunctions::commandMatches(command, ControlPanelTones) && paramCount >= 4)
    {
        uint8_t type = 0, preset = 0;
        uint16_t toneHz = 0, durationMs = 0;
        uint32_t repeatMs = 0;

        for (uint8_t i = 0; i < paramCount; i++)
        {
            if (strcmp(params[i].key, "t") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, type))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "h") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint16_t>(params[i].value, toneHz))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "d") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint16_t>(params[i].value, durationMs))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "p") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint8_t>(params[i].value, preset))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
            else if (strcmp(params[i].key, "r") == 0)
            {
                if (!SystemFunctions::parseUnsigned<uint32_t>(params[i].value, repeatMs))
                {
                    logError(SD_CONFIG_INVALID_PARAMETER, line);
                    return false;
                }
            }
        }

        result = _configController->setControlPanelTones(type, preset, toneHz, durationMs, repeatMs);
    }
    else if (SystemFunctions::commandMatches(command, ConfigSdCardSpeed) && paramCount >= 1)
    {
        uint8_t speed = 0;
        if (!SystemFunctions::parseUnsigned<uint8_t>(params[0].value, speed))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setSdCardInitializeSpeed(speed);
        }
    }
    else if (SystemFunctions::commandMatches(command, ConfigLightSensorThreshold) && paramCount >= 1)
    {
        uint16_t threshold = 0;
        if (!SystemFunctions::parseUnsigned<uint16_t>(params[0].value, threshold))
        {
            result = ConfigResult::InvalidParameter;
        }
        else
        {
            result = _configController->setLightSensorThreshold(threshold);
        }
    }
    else
    {
        logError("Unknown or invalid command", line);
        return false;
    }

    if (result != ConfigResult::Success)
    {
        char errorMsg[64];
        snprintf(errorMsg, sizeof(errorMsg), "Command failed: %s (result=%d)", command, static_cast<uint8_t>(result));
        logError(errorMsg, line);
        return false;
    }

    return true;
}

void SdCardConfigLoader::logError(const char* message, const char* line)
{
    if (_computerSerial)
    {
        _computerSerial->sendError("SD_CFG_ERROR", message);
        if (line)
        {
            _computerSerial->sendError("SD_CFG_LINE", line);
        }
    }
}

void SdCardConfigLoader::logInfo(const char* message)
{
    if (_computerSerial)
    {
        _computerSerial->sendError("SD_CFG_INFO", message);
    }
}

bool SdCardConfigLoader::loadConfigFromSd()
{
    logInfo("Checking for SD config...");
    MicroSdDriver& sdDriver = MicroSdDriver::getInstance();

    // Request exclusive access (closes all open files including logger)
    if (!sdDriver.requestExclusiveAccess())
    {
        logError("Failed to get exclusive SD card access");
        return false;
    }

    if (!checkSdCard())
    {
        sdDriver.releaseExclusiveAccess();
        logInfo("SD card not present or not accessible");
        return false;
    }

    if (!configFileExists())
    {
        sdDriver.releaseExclusiveAccess();
        logInfo("Config file not found on SD card");
        return false;
    }

    logInfo("Loading config from SD card...");

    FsFile* configFile = sdDriver.openFile(MicroSdFileHandle::ConfigLoader,
        SD_CONFIG_FILENAME, O_RDONLY);

    if (!configFile)
    {
        sdDriver.releaseExclusiveAccess();
        logError("Failed to open config file");
        return false;
    }

    // Read and apply commands line by line
    char line[SD_CONFIG_MAX_LINE_LENGTH];
    uint16_t lineNumber = 0;
    uint16_t successCount = 0;
    uint16_t errorCount = 0;

    while (configFile->available())
    {
        int len = configFile->fgets(line, sizeof(line));
        lineNumber++;

        if (len > 0)
        {
            if (applyConfigCommand(line))
            {
                successCount++;
            }
            else
            {
                errorCount++;
            }
        }
    }

    sdDriver.closeFile(MicroSdFileHandle::ConfigLoader);
    sdDriver.releaseExclusiveAccess();

    // Save to EEPROM
    if (successCount > 0)
    {
        logInfo("Saving config to EEPROM...");
        ConfigResult saveResult = _configController->save();

        if (saveResult == ConfigResult::Success)
        {
            logInfo("Config saved to EEPROM");

            _sdConfigPresent = true;

            char summary[64];
            snprintf(summary, sizeof(summary), "SD config loaded: %u commands applied, %u errors", successCount, errorCount);
            logInfo(summary);

            return true;
        }
        else
        {
            logError("Failed to save config to EEPROM");
        }
    }

    return false;
}

bool SdCardConfigLoader::reloadConfigFromSd()
{
    logInfo("Reloading config from SD card...");
    return loadConfigFromSd();
}

bool SdCardConfigLoader::exportConfigToSd()
{
    logInfo("Exporting config to SD card...");
    MicroSdDriver& sdDriver = MicroSdDriver::getInstance();

    // Request exclusive access (closes all open files including logger)
    if (!sdDriver.requestExclusiveAccess())
    {
        logError("Failed to get exclusive SD card access");
        return false;
    }

    if (!checkSdCard())
    {
        sdDriver.releaseExclusiveAccess();
        logError("SD card not present or not accessible");
        return false;
    }

    Config* config = _configController->getConfigPtr();
    if (!config)
    {
        sdDriver.releaseExclusiveAccess();
        logError("Config not available");
        return false;
    }

    FsFile* tempFile = sdDriver.openFile(MicroSdFileHandle::ConfigLoader,
                                         SD_CONFIG_TEMP_FILENAME, O_WRONLY | O_CREAT | O_TRUNC);
    if (!tempFile)
    {
        sdDriver.releaseExclusiveAccess();
        logError("Failed to create temporary config file");
        return false;
    }

    ConfigFileWriter configFile(tempFile);

    // Write header comment
    configFile->println("# PowerControlHub Configuration");
    configFile->println("# Generated by C30 command");
    configFile->println();

    // C3 - Boat name
    if (strlen(config->location.name) > 0)
    {
        configFile->print(ConfigRename);
        configFile->print(":");
        configFile->println(config->location.name);
    }

    // R6 - Relay names (short|long)
    for (uint8_t i = 0; i < ConfigRelayCount; i++)
    {
        configFile->print(RelayRename);
        configFile->print(":");
        configFile->print(i);
        configFile->print("=");
        configFile->print(config->relay.relays[i].shortName);
        configFile->print("|");
        configFile->println(config->relay.relays[i].longName);
    }

    // C5 - Home button mappings
    for (uint8_t i = 0; i < ConfigHomeButtons; i++)
    {
        configFile->print(ConfigMapHomeButton);
        configFile->print(":");
        configFile->print(i);
        configFile->print("=");
        configFile->println(config->relay.homePageMapping[i]);
    }

    // R7 - Button colors
    for (uint8_t i = 0; i < ConfigRelayCount; i++)
    {
        configFile->print(RelaySetButtonColor);
        configFile->print(":");
        configFile->print(i);
        configFile->print("=");
        configFile->println(config->relay.relays[i].buttonImage);
    }

    // R8 - Default relay states
    for (uint8_t i = 0; i < ConfigRelayCount; i++)
    {
        configFile->print(RelaySetDefaultState);
        configFile->print(":");
        configFile->print(i);
        configFile->print("=");
        configFile->println(config->relay.relays[i].defaultState ? "1" : "0");
    }

    // R9 - Linked relays
    for (uint8_t i = 0; i < ConfigMaxLinkedRelays; i++)
    {
        if (config->relay.linkedRelays[i][0] != DefaultValue)
        {
            configFile->print(RelayLink);
            configFile->print(":");
            configFile->print(config->relay.linkedRelays[i][0]);
            configFile->print("=");
            configFile->println(config->relay.linkedRelays[i][1]);
        }
    }

    // R10 - Relay action types
    for (uint8_t i = 0; i < ConfigRelayCount; i++)
    {
        if (config->relay.relays[i].actionType != RelayActionType::Default)
        {
            configFile->print(RelaySetActionType);
            configFile->print(":");
            configFile->print(i);
            configFile->print("=");
            configFile->println(static_cast<uint8_t>(config->relay.relays[i].actionType));
        }
    }

    // R11 - Relay pins (skip disabled)
    for (uint8_t i = 0; i < ConfigRelayCount; i++)
    {
        if (config->relay.relays[i].pin != PinDisabled)
        {
            configFile->print(RelaySetPin);
            configFile->print(":");
            configFile->print(i);
            configFile->print("=");
            configFile->println(config->relay.relays[i].pin);
        }
    }

    // C7 - Vessel type
    configFile->print(ConfigBoatType);
    configFile->print(":v=");
    configFile->println(static_cast<uint8_t>(config->location.locationType));

    // C9 - Sound delay
    configFile->print(ConfigSoundStartDelay);
    configFile->print(":v=");
    configFile->println(config->sound.startDelayMs);

    // C10 - Bluetooth enabled
    configFile->print(ConfigBluetoothEnable);
    configFile->print(":v=");
    configFile->println(config->network.bluetoothEnabled ? "1" : "0");

    // C11 - WiFi enabled
    configFile->print(ConfigWifiEnable);
    configFile->print(":v=");
    configFile->println(config->network.wifiEnabled ? "1" : "0");

    // C12 - WiFi mode
    configFile->print(ConfigWifiMode);
    configFile->print(":v=");
    configFile->println(static_cast<uint8_t>(config->network.accessMode));

    // C13 - WiFi SSID
    configFile->print(ConfigWifiSSID);
    configFile->print(":");
    configFile->println(config->network.ssid);

    // C14 - WiFi password
    configFile->print(ConfigWifiPassword);
    configFile->print(":");
    configFile->println(config->network.password);

    // C15 - WiFi port
    configFile->print(ConfigWifiPort);
    configFile->print(":v=");
    configFile->println(config->network.port);

    // C17 - WiFi AP IP
    configFile->print(ConfigWifiApIpAddress);
    configFile->print(":");
    configFile->println(config->network.apIpAddress);

    // C20 - Timezone offset
    configFile->print(ConfigTimeZoneOffset);
    configFile->print(":v=");
    configFile->println(config->system.timezoneOffset);

    // C21 - MMSI
    configFile->print(ConfigMmsi);
    configFile->print(":");
    configFile->println(config->location.mmsi);

    // C22 - Call sign
    configFile->print(ConfigCallSign);
    configFile->print(":");
    configFile->println(config->location.callSign);

    // C23 - Home port
    configFile->print(ConfigHomePort);
    configFile->print(":");
    configFile->println(config->location.homePort);

    // C24 - LED colors
    configFile->print(ConfigLedColor);
    configFile->print(":t=0;c=0;r=");
    configFile->print(config->led.dayGoodColor[0]);
    configFile->print(";g=");
    configFile->print(config->led.dayGoodColor[1]);
    configFile->print(";b=");
    configFile->println(config->led.dayGoodColor[2]);

    configFile->print(ConfigLedColor);
    configFile->print(":t=0;c=1;r=");
    configFile->print(config->led.dayBadColor[0]);
    configFile->print(";g=");
    configFile->print(config->led.dayBadColor[1]);
    configFile->print(";b=");
    configFile->println(config->led.dayBadColor[2]);

    configFile->print(ConfigLedColor);
    configFile->print(":t=1;c=0;r=");
    configFile->print(config->led.nightGoodColor[0]);
    configFile->print(";g=");
    configFile->print(config->led.nightGoodColor[1]);
    configFile->print(";b=");
    configFile->println(config->led.nightGoodColor[2]);

    configFile->print(ConfigLedColor);
    configFile->print(":t=1;c=1;r=");
    configFile->print(config->led.nightBadColor[0]);
    configFile->print(";g=");
    configFile->print(config->led.nightBadColor[1]);
    configFile->print(";b=");
    configFile->println(config->led.nightBadColor[2]);

    // C25 - LED brightness
    configFile->print(ConfigLedBrightness);
    configFile->print(":t=0;b=");
    configFile->println(config->led.dayBrightness);

    configFile->print(ConfigLedBrightness);
    configFile->print(":t=1;b=");
    configFile->println(config->led.nightBrightness);

    // C26 - LED auto switch
    configFile->print(ConfigLedAutoSwitch);
    configFile->print(":v=");
    configFile->println(config->led.autoSwitch ? "1" : "0");

    // C27 - LED enable states
    configFile->print(ConfigLedEnable);
    configFile->print(":g=");
    configFile->print(config->led.gpsEnabled ? "1" : "0");
    configFile->print(";w=");
    configFile->print(config->led.warningEnabled ? "1" : "0");
    configFile->print(";s=");
    configFile->println(config->led.systemEnabled ? "1" : "0");

    // C28 - Control panel tones
    configFile->print(ControlPanelTones);
    configFile->print(":t=0;h=");
    configFile->print(config->sound.goodToneHz);
    configFile->print(";d=");
    configFile->print(config->sound.goodDurationMs);
    configFile->print(";p=");
    configFile->print(config->sound.goodPreset);
    configFile->println(";r=0");

    configFile->print(ControlPanelTones);
    configFile->print(":t=1;h=");
    configFile->print(config->sound.badToneHz);
    configFile->print(";d=");
    configFile->print(config->sound.badDurationMs);
    configFile->print(";p=");
    configFile->print(config->sound.badPreset);
    configFile->print(";r=");
    configFile->println(config->sound.badRepeatMs);

    bool syncOk = tempFile->sync();
    bool writeOk = !configFile.hasError();
    bool closeOk = sdDriver.closeFile(MicroSdFileHandle::ConfigLoader);

    if (!writeOk || !syncOk || !closeOk)
    {
        sdDriver.deleteFile(SD_CONFIG_TEMP_FILENAME);
        sdDriver.releaseExclusiveAccess();
        logError("Failed to write config file to SD card");
        return false;
    }

    if (!checkSdCard())
    {
        sdDriver.deleteFile(SD_CONFIG_TEMP_FILENAME);
        sdDriver.releaseExclusiveAccess();
        logError("SD card not present or not accessible");
        return false;
    }

    bool hadExistingConfig = sdDriver.fileExists(SD_CONFIG_FILENAME);

    if (hadExistingConfig)
    {
        if (sdDriver.fileExists(SD_CONFIG_BACKUP_FILENAME) &&
            !sdDriver.deleteFile(SD_CONFIG_BACKUP_FILENAME))
        {
            sdDriver.deleteFile(SD_CONFIG_TEMP_FILENAME);
            sdDriver.releaseExclusiveAccess();
            logError("Failed to remove existing config backup");
            return false;
        }

        if (!sdDriver.renameFile(SD_CONFIG_FILENAME, SD_CONFIG_BACKUP_FILENAME))
        {
            sdDriver.deleteFile(SD_CONFIG_TEMP_FILENAME);
            sdDriver.releaseExclusiveAccess();
            logError("Failed to back up existing config file");
            return false;
        }
    }

    if (!sdDriver.renameFile(SD_CONFIG_TEMP_FILENAME, SD_CONFIG_FILENAME))
    {
        if (hadExistingConfig && !sdDriver.renameFile(SD_CONFIG_BACKUP_FILENAME, SD_CONFIG_FILENAME))
        {
            logError("Failed to restore existing config file");
        }

        sdDriver.deleteFile(SD_CONFIG_TEMP_FILENAME);
        sdDriver.releaseExclusiveAccess();
        logError("Failed to replace config file");
        return false;
    }

    if (hadExistingConfig && !sdDriver.deleteFile(SD_CONFIG_BACKUP_FILENAME))
    {
        sdDriver.releaseExclusiveAccess();
        logError("Failed to remove config backup file");
        return false;
    }

    sdDriver.releaseExclusiveAccess();
    logInfo("Config exported to SD card");

    return true;
}

void SdCardConfigLoader::onSdCardReady(bool isNewCard)
{
    if (isNewCard)
    {
        logInfo("New SD card detected - checking for config...");
    }
    else
    {
        logInfo("SD card initialized - checking for config...");
    }

    if (loadConfigFromSd() && _computerSerial)
    {
		_computerSerial->sendDebug("SD card config loaded successfully", "SdCard");
    }
}

#endif
