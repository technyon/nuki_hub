#pragma once

#include <atomic>
#include "networkDevices/NetworkDevice.h"
#ifndef CONFIG_IDF_TARGET_ESP32H2
#include "networkDevices/WifiDevice.h"
#endif
#include <Preferences.h>
#include <vector>
#include <list>
#include "NukiConstants.h"
#include "NukiLockConstants.h"
#include "NukiNetwork.h"
#include "QueryCommand.h"
#include "LockActionResult.h"
#include "NukiOfficial.h"
#include "NukiPublisher.h"
#include "NukiNetworkEntries.h"
#include "EspMillis.h"
#include "DoorSensorOverride.h"

class NukiNetworkLock : public MqttReceiver, public NukiNetworkEntries
{
public:
    explicit NukiNetworkLock(NukiNetwork* network, NukiOfficial* nukiOfficial, Preferences* preferences, char* buffer, size_t bufferSize);
    virtual ~NukiNetworkLock();

    void initialize();
    bool update();

    void publishKeyTurnerState(const NukiLock::KeyTurnerState& keyTurnerState, const NukiLock::KeyTurnerState& lastKeyTurnerState);
    void publishAvailability(const bool available);
    void republishState();
    void publishState(NukiLock::LockState lockState);
    void publishAuthorizationInfo(const std::list<NukiLock::LogEntry>& logEntries, bool latest);
    void clearAuthorizationInfo();
    void publishCommandResult(const char* resultStr);
    void publishLockstateCommandResult(const char* resultStr);
    void publishBatteryReport(const NukiLock::BatteryReport& batteryReport);
    void publishKeypadInfo(const Nuki::AccessoryInfo& info);
    void publishLogEvent(const NukiLock::LogEntry& log);
    void publishGeneralStatistics(const NukiLock::GeneralStatistics& stats);
    void publishDailyStatistics(const std::list<NukiLock::DailyStatistics>& days);
    void publishKeypadConfig(const Nuki::Keypad2Config& config);
    void publishKeypadConfigCommandResult(const char* result);
    void publishBuiltinWifi(const Nuki::WifiConfig& wifi);
    void publishBuiltinWifiScan(const std::list<Nuki::WifiScanEntry>& entries);
    void publishBuiltinMqtt(const Nuki::MqttConfig& mqtt);
    void publishBuiltinCommandResult(const char* result);
    void publishLogEnabled(bool enabled);
    void publishDoorSensorConfig(const Nuki::DoorSensorConfig& config);
    void publishDoorSensorConfigCommandResult(const char* result);
    void publishFingerprints(const std::list<Nuki::FingerprintEntry>& entries);
    void publishFingerprintCommandResult(const char* result);
    void publishConfig(const NukiLock::Config& config);
    void publishAdvancedConfig(const NukiLock::AdvancedConfig& config);
    void publishRssi(const int& rssi);
    void publishRetry(const std::string& message);
    void publishBleAddress(const std::string& address);
    void publishTimeControl(const std::list<NukiLock::TimeControlEntry>& timeControlEntries, uint maxTimeControlEntryCount);
    void publishStatusUpdated(const bool statusUpdated);
    void publishConfigCommandResult(const char* result);
    void publishKeypadCommandResult(const char* result);
    void publishKeypadJsonCommandResult(const char* result);
    void publishTimeControlCommandResult(const char* result);
    void publishAuthCommandResult(const char* result);
    const String& lastCommandResult() const;
    uint32_t commandResultCounter() const;
    void publishOffAction(const int value);
    void publishOverrideDoorSensorOverrideResult(const char* result);

    DoorSensorOverride getRequestDoorSensorOverride();

    void setLockActionReceivedCallback(LockActionResult (*lockActionReceivedCallback)(const char* value));
    void setOfficialUpdateReceivedCallback(void (*officialUpdateReceivedCallback)(const char* path, const char* value));
    void setConfigUpdateReceivedCallback(void (*configUpdateReceivedCallback)(const char* value));
    void setKeypadCommandReceivedCallback(void (*keypadCommandReceivedReceivedCallback)(const char* command, const uint& id, const String& name, const String& code, const int& enabled));
    void setKeypadJsonCommandReceivedCallback(void (*keypadJsonCommandReceivedReceivedCallback)(const char* value));
    void setKeypadConfigReceivedCallback(void (*keypadConfigReceivedCallback)(const char* value));
    void setBuiltinActionReceivedCallback(void (*builtinActionReceivedCallback)(const char* value));
    void setLogEnabledReceivedCallback(void (*logEnabledReceivedCallback)(const char* value));
    void setDoorSensorConfigReceivedCallback(void (*doorSensorConfigReceivedCallback)(const char* value));
    void setFingerprintActionReceivedCallback(void (*fingerprintActionReceivedCallback)(const char* value));
    void setTimeControlCommandReceivedCallback(void (*timeControlCommandReceivedReceivedCallback)(const char* value));
    void setAuthCommandReceivedCallback(void (*authCommandReceivedReceivedCallback)(const char* value));
    void onMqttDataReceived(const char* topic, byte* payload, const unsigned int length) override;
    void setupHASS(int type, uint32_t nukiId, char* nukiName, const char* firmwareVersion, const char* hardwareVersion, bool hasDoorSensor, bool hasKeypad);
    bool hassRefreshRequested();

    const uint32_t getAuthId() const;
    uint32_t getLastRollingLog() const;
    const char* getAuthName();
    const int mqttConnectionState();
    const uint8_t queryCommands();
    // Seconds a client asked the bluetooth connection to be kept open for, once; 0 when none
    int takeConnectionHold();

private:
    const bool comparePrefixedPath(const char* fullPath, const char* subPath);


    void (*_officialUpdateReceivedCallback)(const char* path, const char* value) = nullptr;


    void buildMqttPath(const char* path, char* outPath);

    NukiOfficial* _nukiOfficial = nullptr;

    void recordCommandResult(const char* result);

    String _lastCommandResult;
    uint32_t _commandResultCounter = 0;

    bool _firstTunerStatePublish = true;
    bool _haEnabled = false;
    bool _saveLogEnabled = false;
    bool _offConnected = false;
    bool _hybridRebootOnDisconnect = false;
    bool _isUltra = false;

    String _keypadCommandName = "";
    String _keypadCommandCode = "";
    uint _keypadCommandId = 0;
    int _keypadCommandEnabled = 1;
    uint8_t _queryCommands = 0;
    std::atomic<int> _connectionHoldSeconds{0};
    uint32_t _lastRollingLog = 0;
    bool _lastRollingLogReceived = false;
    uint32_t _authId = 0;
    int64_t _offLastConnected = 0;
    DoorSensorOverride _requestDoorSensorOverride = DoorSensorOverride::NoOverride;

    char _authName[33];


    LockActionResult (*_lockActionReceivedCallback)(const char* value) = nullptr;
    void (*_configUpdateReceivedCallback)(const char* value) = nullptr;
    void (*_keypadCommandReceivedReceivedCallback)(const char* command, const uint& id, const String& name, const String& code, const int& enabled) = nullptr;
    void (*_keypadJsonCommandReceivedReceivedCallback)(const char* value) = nullptr;
    void (*_keypadConfigReceivedCallback)(const char* value) = nullptr;
    void (*_builtinActionReceivedCallback)(const char* value) = nullptr;
    void (*_logEnabledReceivedCallback)(const char* value) = nullptr;
    void (*_doorSensorConfigReceivedCallback)(const char* value) = nullptr;
    void (*_fingerprintActionReceivedCallback)(const char* value) = nullptr;
    void (*_timeControlCommandReceivedReceivedCallback)(const char* value) = nullptr;
    void (*_authCommandReceivedReceivedCallback)(const char* value) = nullptr;
};