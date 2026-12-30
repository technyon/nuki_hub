#include "MqttLogger.h"
#include "networkDevices/NetworkDevice.h"
#include "esp_heap_caps.h"
#include "esp_rom_serial_output.h"
#include "TaskWake.h"

MqttLogger::MqttLogger(NetworkDevice& device, const char* topic, MqttLoggerMode mode)
    : _device(&device), _topic(topic), _mode(mode)
{
    _lock = xSemaphoreCreateRecursiveMutex();
    _pending = xQueueCreate(64, sizeof(PendingLine));
}

size_t MqttLogger::write(uint8_t character)
{
    return write(&character, 1);
}

size_t MqttLogger::write(const uint8_t* data, size_t size)
{
    if(size == 0)
    {
        return 0;
    }
    if(xPortInIsrContext())
    {
        for(size_t i = 0; i < size; i++)
        {
            esp_rom_output_tx_one_char(data[i]);
        }
        return size;
    }
    if(_lock == nullptr)
    {
        return Serial.write(data, size);
    }

    xSemaphoreTakeRecursive(_lock, portMAX_DELAY);
    if(!_sending)
    {
        TaskHandle_t current = xTaskGetCurrentTaskHandle();
        if(_lineLength > 0 && _lineOwner != current)
        {
            sendLine();
        }
        _lineOwner = current;

        for(size_t i = 0; i < size; i++)
        {
            if(data[i] == '\n')
            {
                sendLine();
                continue;
            }
            if(_lineLength == sizeof(_line))
            {
                sendLine();
            }
            _line[_lineLength++] = data[i];
        }
    }
    xSemaphoreGiveRecursive(_lock);
    return size;
}

void MqttLogger::sendLine()
{
    if(_lineLength > 0 && _line[_lineLength - 1] == '\r')
    {
        _lineLength--;
    }
    bool doSerial = _mode == MqttLoggerMode::SerialOnly || _mode == MqttLoggerMode::MqttAndSerial || _mode == MqttLoggerMode::MqttAndSerialAndWeb || _mode == MqttLoggerMode::SerialAndWeb;
    if(_lineLength == 0)
    {
        if(doSerial && coredumpPrinted)
        {
            Serial.println();
        }
        return;
    }
    _sending = true;

    bool doWebSerial = _mode == MqttLoggerMode::MqttAndSerialAndWeb || _mode == MqttLoggerMode::SerialAndWeb;
    bool doMqtt = _mode != MqttLoggerMode::SerialOnly && _mode != MqttLoggerMode::SerialAndWeb;

    if(doMqtt && _backlog != nullptr)
    {
        storeBacklog();
    }
    if(!(doMqtt && queueForMqtt()) && _mode == MqttLoggerMode::MqttAndSerialFallback)
    {
        doSerial = true;
    }
    if(doSerial && coredumpPrinted)
    {
        Serial.write(_line, _lineLength);
        Serial.println();
    }
    if(doWebSerial && wsMessages != nullptr && webSerialClientCount > 0)
    {
        WebsocketMessage message;
        message.socket = -1;
        message.len = _lineLength;
        message.buffer = (char*)malloc(_lineLength);
        if(message.buffer != nullptr)
        {
            memcpy(message.buffer, _line, _lineLength);
            if(xQueueSend(wsMessages, &message, 0) != pdTRUE)
            {
                free(message.buffer);
            }
        }
    }

    _lineLength = 0;
    _sending = false;
}

bool MqttLogger::queueForMqtt()
{
    if(_pending == nullptr || !_device->mqttConnected())
    {
        return false;
    }
    PendingLine pending;
    pending.length = _lineLength;
    pending.text = (char*)malloc(_lineLength);
    if(pending.text == nullptr)
    {
        _notPublished++;
        return false;
    }
    memcpy(pending.text, _line, _lineLength);
    if(xQueueSend(_pending, &pending, 0) != pdTRUE)
    {
        free(pending.text);
        _notPublished++;
        networkTaskWake.wake();
        return false;
    }
    networkTaskWake.wake();
    return true;
}

void MqttLogger::publishPending()
{
    if(_pending == nullptr)
    {
        return;
    }
    PendingLine pending;
    while(xQueueReceive(_pending, &pending, 0) == pdTRUE)
    {
        if(_device->mqttConnected())
        {
            _device->mqttPublish(_topic, 0, true, (const uint8_t*)pending.text, pending.length);
        }
        free(pending.text);
    }

    uint32_t notPublished = _notPublished.exchange(0);
    if(notPublished > 0 && _device->mqttConnected())
    {
        char notice[64];
        snprintf(notice, sizeof(notice), "%lu log lines were not published", (unsigned long)notPublished);
        _device->mqttPublish(_topic, 0, true, notice);
    }
}

void MqttLogger::flush()
{
    publishPending();
    replayBacklog();
}

bool MqttLogger::enableBacklog(uint16_t lines, bool psram)
{
    if(_backlog != nullptr || lines == 0)
    {
        return false;
    }
    char* backlog = (char*)heap_caps_malloc((size_t)lines * MQTT_LOGGER_BACKLOG_LINE_LEN, psram ? MALLOC_CAP_SPIRAM : MALLOC_CAP_8BIT);
    if(backlog == nullptr)
    {
        return false;
    }
    portENTER_CRITICAL(&_backlogMux);
    _backlogLines = lines;
    _backlog = backlog;
    portEXIT_CRITICAL(&_backlogMux);
    return true;
}

void MqttLogger::storeBacklog()
{
    char line[MQTT_LOGGER_BACKLOG_LINE_LEN];
    int len = snprintf(line, sizeof(line), "[+%lu ms] ", (unsigned long)millis());
    if(len < 0 || len >= (int)sizeof(line))
    {
        return;
    }
    size_t copy = _lineLength;
    if(copy > sizeof(line) - 1 - len)
    {
        copy = sizeof(line) - 1 - len;
    }
    memcpy(line + len, _line, copy);
    line[len + copy] = '\0';

    portENTER_CRITICAL(&_backlogMux);
    uint16_t slot = (_backlogHead + _backlogCount) % _backlogLines;
    if(_backlogCount == _backlogLines)
    {
        _backlogHead = (_backlogHead + 1) % _backlogLines;
        _backlogDropped = true;
    }
    else
    {
        _backlogCount++;
    }
    memcpy(_backlog + (size_t)slot * MQTT_LOGGER_BACKLOG_LINE_LEN, line, len + copy + 1);
    portEXIT_CRITICAL(&_backlogMux);
}

void MqttLogger::noteDisconnect()
{
    _backlogWasDisconnected = true;
}

void MqttLogger::replayBacklog()
{
    if(_backlog == nullptr)
    {
        return;
    }
    if(!_device->mqttConnected())
    {
        _backlogWasDisconnected = true;
        return;
    }
    if(!_backlogWasDisconnected.exchange(false))
    {
        return;
    }

    portENTER_CRITICAL(&_backlogMux);
    uint16_t count = _backlogCount;
    bool dropped = _backlogDropped;
    portEXIT_CRITICAL(&_backlogMux);
    if(count == 0)
    {
        return;
    }

    char line[MQTT_LOGGER_BACKLOG_LINE_LEN];
    snprintf(line, sizeof(line), "Replaying the last %u log lines after reconnect%s", count, dropped ? " (older lines were dropped)" : "");
    _device->mqttPublish(_topic, 0, true, line);
    while(true)
    {
        portENTER_CRITICAL(&_backlogMux);
        if(_backlogCount == 0)
        {
            _backlogDropped = false;
            portEXIT_CRITICAL(&_backlogMux);
            break;
        }
        memcpy(line, _backlog + (size_t)_backlogHead * MQTT_LOGGER_BACKLOG_LINE_LEN, MQTT_LOGGER_BACKLOG_LINE_LEN);
        _backlogHead = (_backlogHead + 1) % _backlogLines;
        _backlogCount--;
        portEXIT_CRITICAL(&_backlogMux);
        _device->mqttPublish(_topic, 0, true, line);
    }
    _device->mqttPublish(_topic, 0, true, "End of replayed log");
}
