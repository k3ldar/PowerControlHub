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

#if defined(BLUETOOTH_SUPPORT)

#include "BluetoothRelayService.h"

BluetoothRelayService* BluetoothRelayService::_serviceInstance = nullptr;

BluetoothRelayService::BluetoothRelayService(RelayController* relayController)
    : _relayController(relayController),
      _relayCount(0),
      _service(nullptr),
      _statesChar(nullptr),
      _setChar(nullptr)
{
    if (_relayController)
    {
        _relayCount = _relayController->getRelayCount();
	}
}

BluetoothRelayService::~BluetoothRelayService()
{
    // Free BLE objects in reverse creation order
    if (_setChar)
    {
        delete _setChar;
        _setChar = nullptr;
    }

    if (_statesChar)
    {
        delete _statesChar;
        _statesChar = nullptr;
    }

    if (_service)
    {
        delete _service;
        _service = nullptr;
    }

    if (BluetoothRelayService::_serviceInstance == this)
    {
        BluetoothRelayService::_serviceInstance = nullptr;
    }
}

bool BluetoothRelayService::begin()
{
    if (!_relayController || _relayCount == 0)
    {
        return false;
    }

    // Create service
    _service = new BLEService(RelayServiceUuid);
    if (!_service)
    {
        return false;
    }

    // Create characteristics
    // States characteristic: read/notify with fixed length = _relayCount (0..7 -> 8 bytes typical)
    _statesChar = new BLECharacteristic(RelayStatesCharUuid, BLERead | BLENotify, _relayCount);
    if (!_statesChar)
    {
        return false;
    }

    // Set characteristic: write without response, payload = [idx, state]
    _setChar = new BLECharacteristic(RelaySetCharUuid, BLEWriteWithoutResponse, 2);
    if (!_setChar)
    {
        return false;
    }

    // Add characteristics to service
    _service->addCharacteristic(*_statesChar);
    _service->addCharacteristic(*_setChar);

    // Initialize states
    {
        uint8_t buf[ConfigRelayCount] = {};
        loadStates(buf);
        _statesChar->writeValue(buf, _relayCount);
    }

    // Register write callback
    BluetoothRelayService::_serviceInstance = this;
    _setChar->setEventHandler(BLEWritten, BluetoothRelayService::onRelaySetWritten);

    // Register service with BLE stack
    BLE.addService(*_service);

    return true;
}

const char* BluetoothRelayService::getServiceUUID() const
{
    return RelayServiceUuid;
}

const char* BluetoothRelayService::getServiceName() const
{
    return "Relays";
}

void* BluetoothRelayService::getBLEService()
{
    return _service;
}

void BluetoothRelayService::loop(uint64_t /*currentMillis*/)
{
    // No periodic work required; notifications are sent on change via notifyAll().
}

uint8_t BluetoothRelayService::getCharacteristicCount() const
{
    return 2;
}

void BluetoothRelayService::loadStates(uint8_t* buffer)
{
    for (uint8_t i = 0; i < _relayCount; i++)
    {
        CommandResult result = _relayController->getRelayStatus(i);
		buffer[i] = (result.status > 0) ? 1 : 0;
    }
}

void BluetoothRelayService::notifyAll()
{
    if (!_statesChar || _relayCount == 0 || _relayCount > ConfigRelayCount)
    {
        return;
    }

    uint8_t buf[ConfigRelayCount] = {};
    loadStates(buf);
    _statesChar->writeValue(buf, _relayCount);
}

void BluetoothRelayService::onWriteSet()
{
    if (!_setChar || !_relayController)
    {
        return;
    }

    if (_setChar->valueLength() != 2)
    {
        return;
    }

    uint8_t payload[2] = { 0, 0 };
    _setChar->readValue(payload, 2);

    const uint8_t idx = payload[0];
    const uint8_t state = payload[1];

    if (idx >= _relayCount || (state != 0 && state != 1))
    {
        return;
    }

    // Enforce reserved horn relay and bounds inside handler
    CommandResult result = _relayController->setRelayState(idx, state > 0);

	RelayResult relayResult = static_cast<RelayResult>(result.status);
    if (relayResult == RelayResult::Success)
    {
        notifyAll();
    }
}

void BluetoothRelayService::onRelaySetWritten(BLEDevice /*central*/, BLECharacteristic /*characteristic*/)
{
    if (_serviceInstance)
    {
        _serviceInstance->onWriteSet();
    }
}

#endif