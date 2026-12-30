#pragma once

#include <Arduino.h>
#include <Print.h>
#include "PsychicWebSocket.h"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <atomic>

#define MQTT_MAX_PACKET_SIZE 1024
#define MQTT_LOGGER_BACKLOG_LINE_LEN 160

class NetworkDevice;

extern PsychicWebSocketHandler* websocketHandler;
extern bool coredumpPrinted;

typedef struct
{
    int socket;
    char *buffer;
    size_t len;
} WebsocketMessage;

extern QueueHandle_t wsMessages;
extern std::atomic<uint8_t> webSerialClientCount;

enum MqttLoggerMode
{
    MqttAndSerialFallback = 0,
    SerialOnly = 1,
    MqttOnly = 2,
    MqttAndSerial = 3,
    MqttAndSerialAndWeb = 4,
    SerialAndWeb = 5,
};

class MqttLogger : public Print
{
public:
    MqttLogger(NetworkDevice& device, const char* topic, MqttLoggerMode mode = MqttLoggerMode::MqttAndSerialFallback);

    size_t write(uint8_t character) override;
    size_t write(const uint8_t* data, size_t size) override;
    using Print::write;

    bool enableBacklog(uint16_t lines, bool psram);
    void noteDisconnect();
    void flush();

private:
    struct PendingLine
    {
        char* text;
        uint16_t length;
    };

    void sendLine();
    bool queueForMqtt();
    void publishPending();
    void replayBacklog();
    void storeBacklog();

    NetworkDevice* _device;
    const char* _topic;
    MqttLoggerMode _mode;

    SemaphoreHandle_t _lock;
    QueueHandle_t _pending;
    std::atomic<uint32_t> _notPublished{0};
    TaskHandle_t _lineOwner = nullptr;
    bool _sending = false;
    uint16_t _lineLength = 0;
    uint8_t _line[MQTT_MAX_PACKET_SIZE];

    char* _backlog = nullptr;
    uint16_t _backlogLines = 0;
    uint16_t _backlogHead = 0;
    uint16_t _backlogCount = 0;
    bool _backlogDropped = false;
    std::atomic<bool> _backlogWasDisconnected{false};
    portMUX_TYPE _backlogMux = portMUX_INITIALIZER_UNLOCKED;
};

extern MqttLogger* mqttLogger;
