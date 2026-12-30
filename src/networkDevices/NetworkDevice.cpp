#include <Arduino.h>
#include "NetworkDevice.h"
#include "esp_heap_caps.h"
#include <algorithm>
#include "../Logger.h"

#if !defined(NUKI_HUB_UPDATER)
MqttLogger* mqttLogger = nullptr;
#endif

#ifndef NUKI_HUB_UPDATER
#include "FS.h"
#include "SPIFFS.h"
#include "../MqttTopics.h"
#include "PreferencesKeys.h"
#include "../util/StringUtil.h"

namespace
{
char* readPem(const char* path)
{
    File file = SPIFFS.open(path);
    if(!file || file.isDirectory())
    {
        return nullptr;
    }
    String content = file.readString();
    file.close();
    if(content.length() <= 1)
    {
        return nullptr;
    }
    char* pem = (char*)malloc(content.length() + 1);
    if(pem != nullptr)
    {
        strcpy(pem, content.c_str());
    }
    return pem;
}
}

void NetworkDevice::init()
{
    _useEncryption = false;
    mqttFreeCertificates();
    _mqttServerName.clear();

    if(_preferences->getBool(preference_mqtt_ssl_enabled, false))
    {
        if (!SPIFFS.begin(true))
        {
            Log->println("SPIFFS Mount Failed");
        }
        else
        {
            Log->println("Reading mqtt_ssl.ca");
            _mqttCa = readPem("/mqtt_ssl.ca");
            if(_mqttCa == nullptr)
            {
                Log->println("mqtt_ssl.ca not found");
            }
            else
            {
                _useEncryption = true;
                Log->println("MQTT over TLS.");

                char* cert = readPem("/mqtt_ssl.crt");
                char* key = readPem("/mqtt_ssl.key");
                if(cert != nullptr && key != nullptr)
                {
                    Log->println("MQTT with client certificate.");
                    _mqttCert = cert;
                    _mqttKey = key;
                }
                else
                {
                    Log->println("mqtt_ssl.crt or mqtt_ssl.key not found");
                    free(cert);
                    free(key);
                }

                _mqttServerName = _preferences->getString(preference_mqtt_ssl_server_name, "").c_str();
                if(!_mqttServerName.empty())
                {
                    Log->print("MQTT TLS server name: ");
                    Log->println(_mqttServerName.c_str());
                }
            }
        }
    }

    if (!_useEncryption)
    {
        Log->println("MQTT without TLS.");
    }

    if(mqttLogger == nullptr && (_preferences->getBool(preference_mqtt_log_enabled, false) || _preferences->getBool(preference_webserial_enabled, false)))
    {
        MqttLoggerMode mode;

        if(_preferences->getBool(preference_mqtt_log_enabled, false) && _preferences->getBool(preference_webserial_enabled, false))
        {
            mode = MqttLoggerMode::MqttAndSerialAndWeb;
        }
        else if (_preferences->getBool(preference_webserial_enabled, false))
        {
            mode = MqttLoggerMode::SerialAndWeb;
        }
        else
        {
            mode = MqttLoggerMode::MqttAndSerial;
        }

        const size_t pathSize = 200;
        _path = new char[pathSize];

        String pathStr = _preferences->getString(preference_mqtt_lock_path);
        pathStr.concat(mqtt_topic_log);
        copyBounded(_path, pathStr, pathSize, "MQTT log path");
        mqttLogger = new MqttLogger(*this, _path, mode);
        bool psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > 0;
        mqttLogger->enableBacklog(psram ? 128 : 16, psram);
        Log = mqttLogger;
    }
}

void NetworkDevice::update()
{
    if(_mqttState == MqttState::Connecting && _mqttClient != nullptr && esp_mqtt_client_get_state(_mqttClient) == MQTT_CLIENT_STATE_NOT_STARTED)
    {
        MqttState expected = MqttState::Connecting;
        if(_mqttState.compare_exchange_strong(expected, MqttState::Disconnected))
        {
            MqttEvent event = {};
            event.type = MqttEvent::Type::Disconnected;
            event.reason = MqttDisconnectReason::TCP_DISCONNECTED;
            mqttQueueEvent(event);
        }
    }
    mqttDispatchEvents(true);
}

void NetworkDevice::mqttFreeCertificates()
{
    free(_mqttCa);
    free(_mqttCert);
    free(_mqttKey);
    _mqttCa = nullptr;
    _mqttCert = nullptr;
    _mqttKey = nullptr;
}

void NetworkDevice::mqttEventHandler(void* handlerArgs, esp_event_base_t base, int32_t eventId, void* eventData)
{
    ((NetworkDevice*)handlerArgs)->mqttOnEvent((esp_mqtt_event_handle_t)eventData);
}

bool NetworkDevice::mqttQueueEvent(const MqttEvent& event)
{
    static const size_t maxQueuedMessages = 256;

    MqttEvent* node = (MqttEvent*)malloc(sizeof(MqttEvent));
    if(node != nullptr && _mqttEventsMutex != nullptr)
    {
        *node = event;
        node->next = nullptr;

        xSemaphoreTake(_mqttEventsMutex, portMAX_DELAY);
        bool accepted = event.type != MqttEvent::Type::Message || _mqttEventsCount < maxQueuedMessages;
        if(accepted)
        {
            if(_mqttEventsTail != nullptr)
            {
                _mqttEventsTail->next = node;
            }
            else
            {
                _mqttEventsHead = node;
            }
            _mqttEventsTail = node;
            _mqttEventsCount++;
        }
        xSemaphoreGive(_mqttEventsMutex);

        if(accepted)
        {
            return true;
        }
    }
    free(node);
    free(event.topic);
    free(event.payload);
    return false;
}

void NetworkDevice::mqttOnEvent(esp_mqtt_event_handle_t event)
{
    MqttEvent queued = {};

    switch(event->event_id)
    {
    case MQTT_EVENT_CONNECTED:
    {
        _mqttErrorReason = MqttDisconnectReason::TCP_DISCONNECTED;
        MqttState expected = MqttState::Connecting;
        if(!_mqttEnabled || !_mqttState.compare_exchange_strong(expected, MqttState::Connected))
        {
            esp_mqtt_client_disconnect(event->client);
            break;
        }
        queued.type = MqttEvent::Type::Connected;
        queued.sessionPresent = event->session_present;
        mqttQueueEvent(queued);
        break;
    }
    case MQTT_EVENT_DISCONNECTED:
        if(_mqttState.exchange(MqttState::Disconnected) != MqttState::Disconnected)
        {
            queued.type = MqttEvent::Type::Disconnected;
            queued.reason = _mqttErrorReason;
            mqttQueueEvent(queued);
        }
        _mqttErrorReason = MqttDisconnectReason::TCP_DISCONNECTED;
        break;
    case MQTT_EVENT_ERROR:
        if(event->error_handle == nullptr)
        {
            break;
        }
        if(event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED)
        {
            switch(event->error_handle->connect_return_code)
            {
            case MQTT_CONNECTION_REFUSE_PROTOCOL:
                _mqttErrorReason = MqttDisconnectReason::MQTT_UNACCEPTABLE_PROTOCOL_VERSION;
                break;
            case MQTT_CONNECTION_REFUSE_ID_REJECTED:
                _mqttErrorReason = MqttDisconnectReason::MQTT_IDENTIFIER_REJECTED;
                break;
            case MQTT_CONNECTION_REFUSE_SERVER_UNAVAILABLE:
                _mqttErrorReason = MqttDisconnectReason::MQTT_SERVER_UNAVAILABLE;
                break;
            case MQTT_CONNECTION_REFUSE_BAD_USERNAME:
                _mqttErrorReason = MqttDisconnectReason::MQTT_MALFORMED_CREDENTIALS;
                break;
            case MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED:
                _mqttErrorReason = MqttDisconnectReason::MQTT_NOT_AUTHORIZED;
                break;
            default:
                break;
            }
        }
        else if(event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT)
        {
            if(event->error_handle->esp_tls_cert_verify_flags != 0)
            {
                _mqttErrorReason = MqttDisconnectReason::TLS_BAD_FINGERPRINT;
            }
            Log->printf("MQTT transport error: tls 0x%x, tls stack 0x%x, certificate flags 0x%x, socket errno %d\n",
                        (unsigned)event->error_handle->esp_tls_last_esp_err,
                        (unsigned)event->error_handle->esp_tls_stack_err,
                        (unsigned)event->error_handle->esp_tls_cert_verify_flags,
                        event->error_handle->esp_transport_sock_errno);
        }
        break;
    case MQTT_EVENT_DATA:
    {
        if(event->topic_len > 0)
        {
            _mqttRxTopic.assign(event->topic, event->topic_len);
        }
        if(event->current_data_offset == 0)
        {
            _mqttRxSkip = false;
        }
        if(_mqttRxSkip)
        {
            break;
        }
        queued.type = MqttEvent::Type::Message;
        queued.properties.qos = (uint8_t)event->qos;
        queued.properties.dup = event->dup;
        queued.properties.retain = event->retain;
        queued.properties.packetId = (uint16_t)event->msg_id;
        queued.length = event->data_len > 0 ? (size_t)event->data_len : 0;
        queued.index = (size_t)event->current_data_offset;
        queued.total = (size_t)event->total_data_len;
        queued.topic = strdup(_mqttRxTopic.c_str());
        queued.payload = (uint8_t*)malloc(queued.length + 1);
        if(queued.topic == nullptr || queued.payload == nullptr)
        {
            free(queued.topic);
            free(queued.payload);
            _mqttRxSkip = true;
            break;
        }
        if(queued.length > 0)
        {
            memcpy(queued.payload, event->data, queued.length);
        }
        queued.payload[queued.length] = 0;
        if(!mqttQueueEvent(queued))
        {
            _mqttRxSkip = true;
        }
        break;
    }
    default:
        break;
    }
}

void NetworkDevice::mqttDispatchEvents(bool deliver)
{
    if(_mqttEventsMutex == nullptr || _mqttEventsHead == nullptr)
    {
        return;
    }
    xSemaphoreTake(_mqttEventsMutex, portMAX_DELAY);
    MqttEvent* event = _mqttEventsHead;
    _mqttEventsHead = nullptr;
    _mqttEventsTail = nullptr;
    _mqttEventsCount = 0;
    xSemaphoreGive(_mqttEventsMutex);

    while(event != nullptr)
    {
        if(deliver)
        {
            switch(event->type)
            {
            case MqttEvent::Type::Connected:
                if(_mqttOnConnect)
                {
                    _mqttOnConnect(event->sessionPresent);
                }
                break;
            case MqttEvent::Type::Disconnected:
                if(_mqttOnDisconnect)
                {
                    _mqttOnDisconnect(event->reason);
                }
                break;
            case MqttEvent::Type::Message:
                if(_mqttOnMessage)
                {
                    _mqttOnMessage(event->properties, event->topic, event->payload, event->length, event->index, event->total);
                }
                break;
            }
        }
        MqttEvent* next = event->next;
        free(event->topic);
        free(event->payload);
        free(event);
        event = next;
    }
}

void NetworkDevice::mqttDestroyClient()
{
    _mqttState = MqttState::Disconnected;

    esp_mqtt_client_handle_t client = nullptr;
    if (_mqttClientMutex != nullptr) {
        xSemaphoreTake(_mqttClientMutex, portMAX_DELAY);
    }
    client = _mqttClient;
    _mqttClient = nullptr;
    if (_mqttClientMutex != nullptr) {
        xSemaphoreGive(_mqttClientMutex);
    }

    if(client != nullptr)
    {
        esp_mqtt_client_destroy(client);
    }
}

std::string NetworkDevice::mqttConfigSignature() const
{
    std::string signature = _mqttHost;
    signature += '\n';
    signature += std::to_string(_mqttPort);
    signature += _useEncryption ? "\ntls\n" : "\ntcp\n";
    signature += _mqttServerName;
    signature += '\n';
    signature += _mqttClientId;
    signature += '\n';
    signature += _mqttUser;
    signature += '\n';
    signature += _mqttPassword;
    signature += '\n';
    signature += _mqttWillTopic;
    signature += '\n';
    signature += _mqttWillPayload;
    signature += '\n';
    signature += std::to_string(_mqttWillQos);
    signature += _mqttWillRetain ? "r" : "-";
    signature += _mqttCleanSession ? "c" : "-";
    signature += std::to_string(_mqttKeepAlive);
    return signature;
}

void NetworkDevice::mqttSetClientId(const char *clientId)
{
    _mqttClientId = clientId;
}

void NetworkDevice::mqttSetCleanSession(bool cleanSession)
{
    _mqttCleanSession = cleanSession;
}

void NetworkDevice::mqttSetKeepAlive(uint16_t keepAlive)
{
    _mqttKeepAlive = keepAlive;
}

size_t NetworkDevice::mqttQueueSize()
{
    int bytes = 0;
    if (_mqttClientMutex != nullptr) {
        xSemaphoreTake(_mqttClientMutex, portMAX_DELAY);
    }
    if(_mqttClient != nullptr)
    {
        bytes = esp_mqtt_client_get_outbox_size(_mqttClient);
    }
    if (_mqttClientMutex != nullptr) {
        xSemaphoreGive(_mqttClientMutex);
    }
    return bytes > 0 ? ((size_t)bytes + 1023) / 1024 : 0;
}

uint16_t NetworkDevice::mqttPublish(const char *topic, uint8_t qos, bool retain, const char *payload)
{
    return mqttPublish(topic, qos, retain, (const uint8_t*)payload, payload != nullptr ? strlen(payload) : 0);
}

uint16_t NetworkDevice::mqttPublish(const char *topic, uint8_t qos, bool retain, const uint8_t *payload, size_t length)
{
    if(!_mqttEnabled || std::max(ESP.getMaxAllocHeap(), ESP.getMaxAllocPsram()) < 16384)
    {
        return 0;
    }

    int id = -1;
    if (_mqttClientMutex != nullptr) {
        xSemaphoreTake(_mqttClientMutex, portMAX_DELAY);
    }
    if(_mqttClient != nullptr)
    {
        if(length == 0)
        {
            id = esp_mqtt_client_enqueue(_mqttClient, topic, nullptr, 0, qos, retain, true);
        }
        else
        {
            id = esp_mqtt_client_enqueue(_mqttClient, topic, (const char*)payload, (int)length, qos, retain, true);
        }
    }
    if (_mqttClientMutex != nullptr) {
        xSemaphoreGive(_mqttClientMutex);
    }

    if(id < 0)
    {
        return 0;
    }
    return id > 0 ? (uint16_t)id : 1;
}

bool NetworkDevice::mqttConnected() const
{
    return _mqttState == MqttState::Connected;
}

void NetworkDevice::mqttSetServer(const char *host, uint16_t port)
{
    _mqttHost = host;
    _mqttPort = port;
}

bool NetworkDevice::mqttDisconnected() const
{
    return _mqttState == MqttState::Disconnected;
}

bool NetworkDevice::mqttConnect()
{
    if(_mqttHost.empty() || !_mqttEnabled)
    {
        return false;
    }

    mqttDispatchEvents(true);

    std::string signature = mqttConfigSignature();
    if(_mqttClient != nullptr && signature != _mqttConfigSignature)
    {
        mqttDestroyClient();
    }

    bool started = false;
    if (_mqttClientMutex != nullptr) {
        xSemaphoreTake(_mqttClientMutex, portMAX_DELAY);
    }
    if(_mqttEnabled && _mqttClient == nullptr)
    {
        esp_mqtt_client_config_t config = {};
        config.broker.address.hostname = _mqttHost.c_str();
        config.broker.address.port = _mqttPort;
        config.broker.address.transport = _useEncryption ? MQTT_TRANSPORT_OVER_SSL : MQTT_TRANSPORT_OVER_TCP;
        if(_useEncryption)
        {
            config.broker.verification.certificate = _mqttCa;
            if(!_mqttServerName.empty())
            {
                config.broker.verification.common_name = _mqttServerName.c_str();
            }
            if(_mqttCert != nullptr && _mqttKey != nullptr)
            {
                config.credentials.authentication.certificate = _mqttCert;
                config.credentials.authentication.key = _mqttKey;
            }
        }
        config.credentials.client_id = _mqttClientId.c_str();
        if(!_mqttUser.empty())
        {
            config.credentials.username = _mqttUser.c_str();
            config.credentials.authentication.password = _mqttPassword.c_str();
        }
        if(!_mqttWillTopic.empty())
        {
            config.session.last_will.topic = _mqttWillTopic.c_str();
            config.session.last_will.msg = _mqttWillPayload.c_str();
            config.session.last_will.msg_len = (int)_mqttWillPayload.size();
            config.session.last_will.qos = _mqttWillQos;
            config.session.last_will.retain = _mqttWillRetain;
        }
        config.session.disable_clean_session = !_mqttCleanSession;
        config.session.keepalive = _mqttKeepAlive;
        config.network.disable_auto_reconnect = true;

        _mqttClient = esp_mqtt_client_init(&config);
        if(_mqttClient != nullptr)
        {
            _mqttConfigSignature = signature;
            esp_mqtt_client_register_event(_mqttClient, MQTT_EVENT_ANY, mqttEventHandler, this);
            _mqttState = MqttState::Connecting;
            started = esp_mqtt_client_start(_mqttClient) == ESP_OK;
        }
    }
    else if(_mqttEnabled)
    {
        _mqttState = MqttState::Connecting;
        esp_mqtt_client_connection_state_t clientState = esp_mqtt_client_get_state(_mqttClient);
        if(clientState == MQTT_CLIENT_STATE_WAITING_RECONNECT)
        {
            started = esp_mqtt_client_reconnect(_mqttClient) == ESP_OK;
        }
        else if(clientState == MQTT_CLIENT_STATE_NOT_STARTED)
        {
            started = esp_mqtt_client_start(_mqttClient) == ESP_OK;
        }
    }
    if(!started)
    {
        MqttState expected = MqttState::Connecting;
        _mqttState.compare_exchange_strong(expected, MqttState::Disconnected);
    }
    if (_mqttClientMutex != nullptr) {
        xSemaphoreGive(_mqttClientMutex);
    }

    if(!started)
    {
        Log->println("MQTT connect attempt could not be started");
    }
    return started;
}

bool NetworkDevice::mqttDisconnect(bool force)
{
    bool wasActive = _mqttState.exchange(MqttState::Disconnected) != MqttState::Disconnected;

    if (_mqttClientMutex != nullptr) {
        xSemaphoreTake(_mqttClientMutex, portMAX_DELAY);
    }
    if(_mqttClient != nullptr)
    {
        esp_mqtt_client_disconnect(_mqttClient);
    }
    if (_mqttClientMutex != nullptr) {
        xSemaphoreGive(_mqttClientMutex);
    }

    if(wasActive)
    {
        MqttEvent event = {};
        event.type = MqttEvent::Type::Disconnected;
        event.reason = MqttDisconnectReason::USER_OK;
        mqttQueueEvent(event);
    }
    return true;
}

void NetworkDevice::mqttSetWill(const char *topic, uint8_t qos, bool retain, const char *payload)
{
    _mqttWillTopic = topic;
    _mqttWillPayload = payload;
    _mqttWillQos = qos;
    _mqttWillRetain = retain;
}

void NetworkDevice::mqttSetCredentials(const char *username, const char *password)
{
    _mqttUser = username;
    _mqttPassword = password;
}

void NetworkDevice::mqttOnMessage(MqttOnMessageCallback callback)
{
    _mqttOnMessage = callback;
}

void NetworkDevice::mqttOnConnect(MqttOnConnectCallback callback)
{
    _mqttOnConnect = callback;
}

void NetworkDevice::mqttOnDisconnect(MqttOnDisconnectCallback callback)
{
    _mqttOnDisconnect = callback;
}

uint16_t NetworkDevice::mqttSubscribe(const char *topic, uint8_t qos)
{
    int id = -1;
    if (_mqttClientMutex != nullptr) {
        xSemaphoreTake(_mqttClientMutex, portMAX_DELAY);
    }
    if(_mqttClient != nullptr && _mqttState == MqttState::Connected)
    {
        id = esp_mqtt_client_subscribe_single(_mqttClient, topic, qos);
    }
    if (_mqttClientMutex != nullptr) {
        xSemaphoreGive(_mqttClientMutex);
    }
    return id > 0 ? (uint16_t)id : 0;
}

void NetworkDevice::mqttDisable()
{
    _mqttEnabled = false;
    mqttDisconnect(true);
}

void NetworkDevice::mqttRestart()
{
    mqttDisconnect(true);
    mqttDestroyClient();
    _mqttUser.clear();
    _mqttPassword.clear();
    init();
}

bool NetworkDevice::isEncrypted()
{
    return _useEncryption;
}
#else
void NetworkDevice::update()
{
}
#endif
