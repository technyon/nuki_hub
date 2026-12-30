#pragma once

#include <functional>
#include <stddef.h>
#include <stdint.h>

enum class MqttDisconnectReason : uint8_t
{
    USER_OK,
    MQTT_UNACCEPTABLE_PROTOCOL_VERSION,
    MQTT_IDENTIFIER_REJECTED,
    MQTT_SERVER_UNAVAILABLE,
    MQTT_MALFORMED_CREDENTIALS,
    MQTT_NOT_AUTHORIZED,
    TLS_BAD_FINGERPRINT,
    TCP_DISCONNECTED
};

struct MqttMessageProperties
{
    uint8_t qos;
    bool dup;
    bool retain;
    uint16_t packetId;
};

typedef std::function<void(bool sessionPresent)> MqttOnConnectCallback;
typedef std::function<void(MqttDisconnectReason reason)> MqttOnDisconnectCallback;
typedef std::function<void(const MqttMessageProperties& properties, const char* topic, const uint8_t* payload, size_t len, size_t index, size_t total)> MqttOnMessageCallback;
