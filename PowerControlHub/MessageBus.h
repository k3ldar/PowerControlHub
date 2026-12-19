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
#pragma once
#include <functional>
#include <vector>
#include <stdint.h>

#include "SystemDefinitions.h"

struct WarningChanged
{
    using Callback = std::function<void(uint32_t mask)>;
};

struct TemperatureUpdated
{
    using Callback = std::function<void(float newTemp)>;
};

struct HumidityUpdated
{
    using Callback = std::function<void(uint8_t newHumidity)>;
};

struct LightSensorUpdated
{
    using Callback = std::function<void(bool isDayTime, uint16_t lightLevel, uint16_t averageLightLevel)>;
};

struct WaterLevelUpdated
{
    using Callback = std::function<void(uint16_t newWaterLevel, uint16_t averageWaterLevel)>;
};

struct WifiConnectionStateChanged
{
    using Callback = std::function<void(WifiConnectionState status)>;
};

struct WifiSignalStrengthChanged
{
    using Callback = std::function<void(uint16_t strength)>;
};

struct WifiServerProcessingRequestChanged
{
    using Callback = std::function<void(const char* method, const char* path, const char* query, bool isProcessing)>;
};

struct RelayStatusChanged
{
    using Callback = std::function<void(uint8_t status)>;
};

struct GpsLocationUpdated
{
    using Callback = std::function<void(double latitude, double longitude)>;
};

struct GpsAltitudeUpdated
{
    using Callback = std::function<void(double altitude)>;
};

struct GpsSpeedUpdated
{
    using Callback = std::function<void(double speedKmh, double course)>;
};

struct SystemMetricsUpdated
{
    using Callback = std::function<void()>;
};

struct BinaryPresenceUpdated
{
    using Callback = std::function<void(bool detected, const char* sensorName)>;
};

struct BearingUpdated
{
    using Callback = std::function<void(float bearing)>;
};

struct CompassTemperatureUpdated
{
    using Callback = std::function<void(float temp)>;
};

struct SpeedUpdated
{
    using Callback = std::function<void(double speedKmh)>;
};

struct GpsDirectionUpdated
{
    using Callback = std::function<void(const char* direction)>;
};

struct GpsDistanceUpdated
{
    using Callback = std::function<void(double distanceKm)>;
};

struct GpsSatellitesUpdated
{
    using Callback = std::function<void(uint32_t satellites)>;
};

struct WaterPumpActiveUpdated
{
    using Callback = std::function<void(bool active)>;
};

struct DaytimeUpdated
{
    using Callback = std::function<void(bool isDaytime)>;
};

struct HornActiveUpdated
{
    using Callback = std::function<void(bool active)>;
};

struct SoundSignalUpdated
{
    using Callback = std::function<void(bool active)>;
};

struct CpuUsageUpdated
{
    using Callback = std::function<void(uint8_t usage)>;
};

struct MemoryUsageUpdated
{
    using Callback = std::function<void(uint16_t freeBytes)>;
};

struct MqttConnected
{
    using Callback = std::function<void()>;
};

struct MqttDisconnected
{
    using Callback = std::function<void()>;
};

struct MqttMessageReceived
{
    using Callback = std::function<void(const char* topic, const char* payload)>;
};

struct RebootRequested
{
    using Callback = std::function<void()>;
};

class MessageBus {
private:
    template<typename Event>
    std::vector<typename Event::Callback>& getVector()
    {
        static std::vector<typename Event::Callback> vec;
        return vec;
    }
public:
    template<typename Event, typename Callback>
    void subscribe(Callback cb)
    {
        auto& vec = getVector<Event>();
        vec.push_back(cb);
    }

    template<typename Event, typename... Args>
    void publish(Args&&... args)
    {
        auto& vec = getVector<Event>();
        size_t count = vec.size();
        for (size_t i = 0; i < count; i++)
        {
            auto cb = vec[i];
            cb(std::forward<Args>(args)...);
        }
    }

};