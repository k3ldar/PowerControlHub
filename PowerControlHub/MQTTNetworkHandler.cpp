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
#include "MQTTNetworkHandler.h"
#include "ConfigManager.h"
#include "SystemDefinitions.h"
#include "SystemFunctions.h"

#if defined(MQTT_SUPPORT)
#include "MQTTController.h"
#endif

constexpr size_t JsonStringEscapeExpansion = 6;
constexpr size_t MqttBrokerJsonBufferSize = (ConfigMqttBrokerLength - 1) * JsonStringEscapeExpansion + 1;
constexpr size_t MqttUsernameJsonBufferSize = (ConfigMqttUsernameLength - 1) * JsonStringEscapeExpansion + 1;
constexpr size_t MqttDeviceIdJsonBufferSize = (ConfigMqttDeviceIdLength - 1) * JsonStringEscapeExpansion + 1;
constexpr size_t MqttDiscoveryPrefixJsonBufferSize = (ConfigMqttDiscoveryPrefixLength - 1) * JsonStringEscapeExpansion + 1;

MQTTNetworkHandler::MQTTNetworkHandler(MQTTController* mqttController)
	: _mqttController(mqttController)
{
}

static const char* getParamValue(const StringKeyValue params[], uint8_t paramCount, const char* key)
{
	for (uint8_t i = 0; i < paramCount; ++i)
	{
		if (strcmp(params[i].key, key) == 0)
			return params[i].value;
	}

	return nullptr;
}

static void writeSuccess(char* buffer, size_t size, const char* command, const char* value)
{
	if (value)
	{
		snprintf(buffer, size, "\"success\":true,\"command\":\"%s\",\"v\":\"%s\"", command, value);
	}
	else
	{
		snprintf(buffer, size, "\"success\":true,\"command\":\"%s\"", command);
	}
}

static void writeError(char* buffer, size_t size, const char* message)
{
	snprintf(buffer, size, "\"success\":false,\"error\":\"%s\"", message);
}

void MQTTNetworkHandler::writeStatusJson(IWifiClient* client)
{
	Config* config = ConfigManager::getConfigPtr();

	if (!config)
	{
		client->print("\"mqtt\":{\"error\":\"Config not available\"}");
		return;
	}

	char safeValue[MqttBrokerJsonBufferSize];

	client->print("\"mqtt\":{");

	client->print("\"enabled\":");
	client->print(config->mqtt.enabled ? "true" : "false");
	client->print(",");

	SystemFunctions::sanitizeJsonString(config->mqtt.broker, safeValue, sizeof(safeValue));
	client->print("\"broker\":\"");
	client->print(safeValue);
	client->print("\",");

	client->print("\"port\":");
	client->print(config->mqtt.port);
	client->print(",");

	SystemFunctions::sanitizeJsonString(config->mqtt.username, safeValue, sizeof(safeValue));
	client->print("\"username\":\"");
	client->print(safeValue);
	client->print("\",");

	client->print("\"password\":\"***\",");

	SystemFunctions::sanitizeJsonString(config->mqtt.deviceId, safeValue, sizeof(safeValue));
	client->print("\"deviceId\":\"");
	client->print(safeValue);
	client->print("\",");

	client->print("\"useHomeAssistantDiscovery\":");
	client->print(config->mqtt.useHomeAssistantDiscovery ? "true" : "false");
	client->print(",");

	client->print("\"keepAliveInterval\":");
	client->print(config->mqtt.keepAliveInterval);
	client->print(",");

	SystemFunctions::sanitizeJsonString(config->mqtt.discoveryPrefix, safeValue, sizeof(safeValue));
	client->print("\"discoveryPrefix\":\"");
	client->print(safeValue);
	client->print("\"}");
}

void MQTTNetworkHandler::formatWifiStatusJson(IWifiClient* client)
{
	writeStatusJson(client);
}

CommandResult MQTTNetworkHandler::handleRequest(const char* method,
	const char* command,
	StringKeyValue* params,
	uint8_t paramCount,
	char* responseBuffer,
	size_t bufferSize)
{
	(void)method;

	Config* config = ConfigManager::getConfigPtr();

	if (config == nullptr)
	{
		writeError(responseBuffer, bufferSize, "Config not available");
		return CommandResult::ok();
	}

	const char* v = getParamValue(params, paramCount, "v");

#if defined(MQTT_SUPPORT)
	if (command[0] == '\0')
	{
		char safeBroker[MqttBrokerJsonBufferSize];
		char safeUsername[MqttUsernameJsonBufferSize];
		char safeDeviceId[MqttDeviceIdJsonBufferSize];
		char safeDiscoveryPrefix[MqttDiscoveryPrefixJsonBufferSize];

		SystemFunctions::sanitizeJsonString(config->mqtt.broker, safeBroker, sizeof(safeBroker));
		SystemFunctions::sanitizeJsonString(config->mqtt.username, safeUsername, sizeof(safeUsername));
		SystemFunctions::sanitizeJsonString(config->mqtt.deviceId, safeDeviceId, sizeof(safeDeviceId));
		SystemFunctions::sanitizeJsonString(config->mqtt.discoveryPrefix, safeDiscoveryPrefix, sizeof(safeDiscoveryPrefix));

		snprintf(responseBuffer, bufferSize,
			"\"success\":true,"
			"\"enabled\":%s,"
			"\"broker\":\"%s\","
			"\"port\":%u,"
			"\"username\":\"%s\","
			"\"password\":\"***\","
			"\"deviceId\":\"%s\","
			"\"useHomeAssistantDiscovery\":%s,"
			"\"keepAliveInterval\":%u,"
			"\"discoveryPrefix\":\"%s\"",
			config->mqtt.enabled ? "true" : "false",
			safeBroker,
			config->mqtt.port,
			safeUsername,
			safeDeviceId,
			config->mqtt.useHomeAssistantDiscovery ? "true" : "false",
			config->mqtt.keepAliveInterval,
			safeDiscoveryPrefix);
		return CommandResult::ok();
	}

	if (SystemFunctions::commandMatches(command, MqttConfigEnable))
	{
		if (v)
		{
			config->mqtt.enabled = (v[0] == '1');
			writeSuccess(responseBuffer, bufferSize, command, nullptr);
		}
		else
		{
			char buf[2];
			snprintf(buf, sizeof(buf), "%d", config->mqtt.enabled ? 1 : 0);
			writeSuccess(responseBuffer, bufferSize, command, buf);
		}

		return CommandResult::ok();
	}
	else if (SystemFunctions::commandMatches(command, MqttConfigBroker))
	{
		if (v)
		{
			strncpy(config->mqtt.broker, v, ConfigMqttBrokerLength - 1);
			config->mqtt.broker[ConfigMqttBrokerLength - 1] = '\0';
			writeSuccess(responseBuffer, bufferSize, command, nullptr);
		}
		else
		{
			char safeBroker[MqttBrokerJsonBufferSize];
			SystemFunctions::sanitizeJsonString(config->mqtt.broker, safeBroker, sizeof(safeBroker));
			writeSuccess(responseBuffer, bufferSize, command, safeBroker);
		}

		return CommandResult::ok();
	}
	else if (SystemFunctions::commandMatches(command, MqttConfigPort))
	{
		if (v)
		{
			uint16_t port = 0;

			if (!SystemFunctions::parseUnsigned(v, port) || port == 0)
			{
				writeError(responseBuffer, bufferSize, "Invalid port");
			}
			else
			{
				config->mqtt.port = port;
				writeSuccess(responseBuffer, bufferSize, command, nullptr);
			}
		}
		else
		{
			char buf[8];
			snprintf(buf, sizeof(buf), "%u", config->mqtt.port);
			writeSuccess(responseBuffer, bufferSize, command, buf);
		}

		return CommandResult::ok();
	}
	else if (SystemFunctions::commandMatches(command, MqttConfigUsername))
	{
		if (v)
		{
			strncpy(config->mqtt.username, v, ConfigMqttUsernameLength - 1);
			config->mqtt.username[ConfigMqttUsernameLength - 1] = '\0';
			writeSuccess(responseBuffer, bufferSize, command, nullptr);
		}
		else
		{
			char safeUsername[MqttUsernameJsonBufferSize];
			SystemFunctions::sanitizeJsonString(config->mqtt.username, safeUsername, sizeof(safeUsername));
			writeSuccess(responseBuffer, bufferSize, command, safeUsername);
		}

		return CommandResult::ok();
	}
	else if (SystemFunctions::commandMatches(command, MqttConfigPassword))
	{
		if (v)
		{
			strncpy(config->mqtt.password, v, ConfigMqttPasswordLength - 1);
			config->mqtt.password[ConfigMqttPasswordLength - 1] = '\0';
			writeSuccess(responseBuffer, bufferSize, command, nullptr);
		}
		else
		{
			writeSuccess(responseBuffer, bufferSize, command, "***");
		}

		return CommandResult::ok();
	}
	else if (SystemFunctions::commandMatches(command, MqttConfigDeviceId))
	{
		if (v)
		{
			strncpy(config->mqtt.deviceId, v, ConfigMqttDeviceIdLength - 1);
			config->mqtt.deviceId[ConfigMqttDeviceIdLength - 1] = '\0';
			writeSuccess(responseBuffer, bufferSize, command, nullptr);
		}
		else
		{
			char safeDeviceId[MqttDeviceIdJsonBufferSize];
			SystemFunctions::sanitizeJsonString(config->mqtt.deviceId, safeDeviceId, sizeof(safeDeviceId));
			writeSuccess(responseBuffer, bufferSize, command, safeDeviceId);
		}

		return CommandResult::ok();
	}
	else if (SystemFunctions::commandMatches(command, MqttConfigHADiscovery))
	{
		if (v)
		{
			config->mqtt.useHomeAssistantDiscovery = (v[0] == '1');
			writeSuccess(responseBuffer, bufferSize, command, nullptr);
		}
		else
		{
			char buf[2];
			snprintf(buf, sizeof(buf), "%d", config->mqtt.useHomeAssistantDiscovery ? 1 : 0);
			writeSuccess(responseBuffer, bufferSize, command, buf);
		}

		return CommandResult::ok();
	}
	else if (SystemFunctions::commandMatches(command, MqttConfigKeepAlive))
	{
		if (v)
		{
			uint16_t keepAlive = 0;

			if (!SystemFunctions::parseUnsigned(v, keepAlive) || keepAlive == 0)
			{
				writeError(responseBuffer, bufferSize, "Invalid keep-alive");
			}
			else
			{
				config->mqtt.keepAliveInterval = keepAlive;
				writeSuccess(responseBuffer, bufferSize, command, nullptr);
			}
		}
		else
		{
			char buf[8];
			snprintf(buf, sizeof(buf), "%u", config->mqtt.keepAliveInterval);
			writeSuccess(responseBuffer, bufferSize, command, buf);
		}

		return CommandResult::ok();
	}
	else if (SystemFunctions::commandMatches(command, MqttConfigState))
	{
		bool isConnected = false;

		if (_mqttController != nullptr)
			isConnected = _mqttController->isConnected();

		char buf[2];
		snprintf(buf, sizeof(buf), "%d", isConnected ? 1 : 0);
		writeSuccess(responseBuffer, bufferSize, command, buf);
		return CommandResult::ok();
	}
	else if (SystemFunctions::commandMatches(command, MqttConfigDiscoveryPrefix))
	{
		if (v)
		{
			strncpy(config->mqtt.discoveryPrefix, v, ConfigMqttDiscoveryPrefixLength - 1);
			config->mqtt.discoveryPrefix[ConfigMqttDiscoveryPrefixLength - 1] = '\0';
			writeSuccess(responseBuffer, bufferSize, command, nullptr);
		}
		else
		{
			char safeDiscoveryPrefix[MqttDiscoveryPrefixJsonBufferSize];
			SystemFunctions::sanitizeJsonString(config->mqtt.discoveryPrefix, safeDiscoveryPrefix, sizeof(safeDiscoveryPrefix));
			writeSuccess(responseBuffer, bufferSize, command, safeDiscoveryPrefix);
		}

		return CommandResult::ok();
	}
#endif

	writeError(responseBuffer, bufferSize, "Invalid command");
	return CommandResult::ok();
}
