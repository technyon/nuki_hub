#pragma once

#ifndef NUKI_HUB_UPDATER
#include <atomic>
#include <string>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "mqtt_client.h"
#include "MqttTypes.h"
#endif
#include "IPConfiguration.h"

class NetworkDevice
{
public:
    explicit NetworkDevice(const String& hostname, Preferences* preferences, const IPConfiguration* ipConfiguration)
        : _hostname(hostname),
          _preferences(preferences),
          _ipConfiguration(ipConfiguration)
    {
#ifndef NUKI_HUB_UPDATER
        _mqttClientMutex = xSemaphoreCreateMutex();
        _mqttEventsMutex = xSemaphoreCreateMutex();
#endif
    }

    virtual ~NetworkDevice() {
#ifndef NUKI_HUB_UPDATER
        mqttDestroyClient();
        mqttDispatchEvents(false);
        mqttFreeCertificates();
        if (_mqttEventsMutex != nullptr) {
            vSemaphoreDelete(_mqttEventsMutex);
        }
        if (_mqttClientMutex != nullptr) {
            vSemaphoreDelete(_mqttClientMutex);
        }
#endif
    }

    virtual const String deviceName() const = 0;

    virtual void initialize() = 0;
    virtual void reconfigure() = 0;

    virtual void update();
    virtual void scan(bool passive = false, bool async = true) = 0;
    virtual bool isConnected() = 0;
    virtual bool isApOpen() = 0;
    virtual int8_t signalStrength() = 0;

    virtual String localIP() = 0;
    virtual String BSSIDstr() = 0;

#ifndef NUKI_HUB_UPDATER
    virtual bool isEncrypted();
    virtual bool mqttConnect();
    virtual bool mqttDisconnect(bool force);
    virtual void mqttDisable();
    virtual void mqttRestart();
    virtual bool mqttConnected() const;
    virtual size_t mqttQueueSize();
    virtual bool mqttDisconnected() const;

    virtual uint16_t mqttPublish(const char* topic, uint8_t qos, bool retain, const char* payload);
    virtual uint16_t mqttPublish(const char* topic, uint8_t qos, bool retain, const uint8_t* payload, size_t length);
    virtual uint16_t mqttSubscribe(const char* topic, uint8_t qos);

    virtual void mqttSetServer(const char* host, uint16_t port);
    virtual void mqttSetClientId(const char* clientId);
    virtual void mqttSetCleanSession(bool cleanSession);
    virtual void mqttSetKeepAlive(uint16_t keepAlive);
    virtual void mqttSetWill(const char* topic, uint8_t qos, bool retain, const char* payload);
    virtual void mqttSetCredentials(const char* username, const char* password);

    virtual void mqttOnMessage(MqttOnMessageCallback callback);
    virtual void mqttOnConnect(MqttOnConnectCallback callback);
    virtual void mqttOnDisconnect(MqttOnDisconnectCallback callback);
#endif

protected:
    const IPConfiguration* _ipConfiguration = nullptr;
    Preferences* _preferences = nullptr;
#ifndef NUKI_HUB_UPDATER
    enum class MqttState : uint8_t
    {
        Disconnected,
        Connecting,
        Connected
    };

    struct MqttEvent
    {
        enum class Type : uint8_t
        {
            Connected,
            Disconnected,
            Message
        };

        Type type;
        bool sessionPresent;
        MqttDisconnectReason reason;
        MqttMessageProperties properties;
        char* topic;
        uint8_t* payload;
        size_t length;
        size_t index;
        size_t total;
        MqttEvent* next;
    };

    void init();

    static void mqttEventHandler(void* handlerArgs, esp_event_base_t base, int32_t eventId, void* eventData);
    void mqttOnEvent(esp_mqtt_event_handle_t event);
    bool mqttQueueEvent(const MqttEvent& event);
    std::string mqttConfigSignature() const;
    void mqttDispatchEvents(bool deliver);
    void mqttDestroyClient();
    void mqttFreeCertificates();

    esp_mqtt_client_handle_t _mqttClient = nullptr;
    SemaphoreHandle_t _mqttClientMutex = nullptr;
    SemaphoreHandle_t _mqttEventsMutex = nullptr;
    MqttEvent* _mqttEventsHead = nullptr;
    MqttEvent* _mqttEventsTail = nullptr;
    size_t _mqttEventsCount = 0;
    std::atomic<MqttState> _mqttState{MqttState::Disconnected};
    std::string _mqttConfigSignature;
    MqttDisconnectReason _mqttErrorReason = MqttDisconnectReason::TCP_DISCONNECTED;
    std::string _mqttRxTopic;
    bool _mqttRxSkip = false;

    MqttOnConnectCallback _mqttOnConnect = nullptr;
    MqttOnDisconnectCallback _mqttOnDisconnect = nullptr;
    MqttOnMessageCallback _mqttOnMessage = nullptr;

    std::string _mqttHost;
    uint16_t _mqttPort = 0;
    std::string _mqttClientId;
    std::string _mqttUser;
    std::string _mqttPassword;
    std::string _mqttWillTopic;
    std::string _mqttWillPayload;
    uint8_t _mqttWillQos = 0;
    bool _mqttWillRetain = false;
    bool _mqttCleanSession = true;
    uint16_t _mqttKeepAlive = 60;
    std::string _mqttServerName;
    char* _mqttCa = nullptr;
    char* _mqttCert = nullptr;
    char* _mqttKey = nullptr;

    bool _useEncryption = false;
    std::atomic<bool> _mqttEnabled{true};
    char* _path = nullptr;
#endif

    const String _hostname;
};
