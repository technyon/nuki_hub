#pragma once

#include <atomic>

#include "util/NukiConnectionHold.h"
#include <functional>
#include "NukiNetworkLock.h"
#include "NukiConstants.h"
#include "NukiDataTypes.h"
#include "BleScanner.h"
#include "NukiLock.h"
#include "Gpio.h"
#include "LockActionResult.h"
#include "NukiDeviceId.h"
#include "NukiOfficial.h"
#include "EspMillis.h"
#include "util/NukiRetryHandler.h"
#include "util/NukiHelper.h"
#include <NukiLockUtils.h>
#include "NukiCommandHandler.h"
#include "NukiEntryReader.h"

struct NukiLockCommandTraits
{
    using KeypadEntry = NukiLock::KeypadEntry;
    using NewKeypadEntry = NukiLock::NewKeypadEntry;
    using UpdatedKeypadEntry = NukiLock::UpdatedKeypadEntry;
    using AuthorizationEntry = NukiLock::AuthorizationEntry;
    using NewAuthorizationEntry = NukiLock::NewAuthorizationEntry;
    using UpdatedAuthorizationEntry = NukiLock::UpdatedAuthorizationEntry;
    using TimeControlEntry = NukiLock::TimeControlEntry;
    using NewTimeControlEntry = NukiLock::NewTimeControlEntry;
    using LockAction = NukiLock::LockAction;

    static void cmdResultToString(const Nuki::CmdResult result, char* str)
    {
        NukiLock::cmdResultToString(result, str);
    }

    static void printCommandResult(const Nuki::CmdResult result)
    {
        NukiHelper::printCommandResult(result);
    }

    using LogEntry = NukiLock::LogEntry;

    static const char* deviceName()
    {
        return "Lock";
    }

    static const char* deviceNameLower()
    {
        return "lock";
    }

    static const char* maxKeypadCodeCountKey()
    {
        return preference_lock_max_keypad_code_count;
    }

    static const char* maxTimeControlEntryCountKey()
    {
        return preference_lock_max_timecontrol_entry_count;
    }

    static const char* maxAuthEntryCountKey()
    {
        return preference_lock_max_auth_entry_count;
    }

    static LockAction lockActionToEnum(const char* str)
    {
        return NukiHelper::lockActionToEnum(str);
    }
};

class NukiWrapper : public Nuki::SmartlockEventHandler, public NukiCommandHandler<NukiWrapper, NukiLockCommandTraits>, public NukiEntryReader<NukiWrapper, NukiLockCommandTraits>
{
public:
    friend class NukiCommandHandler<NukiWrapper, NukiLockCommandTraits>;
    friend class NukiEntryReader<NukiWrapper, NukiLockCommandTraits>;
    NukiWrapper(const std::string& deviceName, NukiDeviceId* deviceId, BleScanner::Scanner* scanner, NukiNetworkLock* network, NukiOfficial* nukiOfficial, Gpio* gpio, Preferences* preferences, char* buffer, size_t bufferSize);
    virtual ~NukiWrapper();

    void initialize();
    void readSettings();
    void update(bool reboot = false);

    void lock();
    void unlock();
    void unlatch();
    void lockngo();
    void lockngounlatch();

    const bool hasConnected() const;
    const bool isPinValid();
    void setPin(const uint16_t pin);
    void setUltraPin(const uint32_t pin);
    const uint16_t getPin();
    const uint32_t getUltraPin();
    void unpair();

    void disableWatchdog();

    const NukiLock::KeyTurnerState& keyTurnerState();
    const bool isPaired() const;
    const bool hasKeypad() const;
    uint8_t configUnknownBytes(unsigned char* dst, uint8_t maxLen) const;
    uint8_t advancedConfigUnknownBytes(unsigned char* dst, uint8_t maxLen) const;
    uint16_t configPayloadLength() const;
    uint16_t advancedConfigPayloadLength() const;
    size_t configBytes(unsigned char* dst, size_t maxLen) const;
    size_t advancedConfigBytes(unsigned char* dst, size_t maxLen) const;
    const NukiRetryHandler* retryHandler() const;
    int64_t lastStateQueryOkTs() const;
    int rssi() const;
    bool authEntriesRead() const;
    uint16_t authEntryCount(uint8_t idType) const;
    bool hasDoorSensor() const;
    const bool offConnected();
    const BLEAddress getBleAddress() const;
    const uint8_t restartController() const;

    const std::string firmwareVersion() const;
    NukiLock::NukiLock& nukiDevice();
    const std::string name() const;
    LockActionResult onLockActionReceived(const char* value);
    void requestUpdate(uint8_t updates);
    const std::list<NukiLock::KeypadEntry>& keypadEntries() const;
    const std::list<NukiLock::TimeControlEntry>& timeControlEntries() const;
    const std::list<NukiLock::AuthorizationEntry>& authEntries() const;
    const std::string hardwareVersion() const;


    void notify(Nuki::EventType eventType) override;

private:
    static LockActionResult onLockActionReceivedCallback(const char* value);
    static void onOfficialUpdateReceivedCallback(const char* topic, const char* value);
    static void onConfigUpdateReceivedCallback(const char* value);
    static void onKeypadCommandReceivedCallback(const char* command, const uint& id, const String& name, const String& code, const int& enabled);
    static void onKeypadJsonCommandReceivedCallback(const char* value);
    static void onKeypadConfigReceivedCallback(const char* value);
    static void onBuiltinActionReceivedCallback(const char* value);
    static void onLogEnabledReceivedCallback(const char* value);
    static void onDoorSensorConfigReceivedCallback(const char* value);
    static void onFingerprintActionReceivedCallback(const char* value);
    static void onTimeControlCommandReceivedCallback(const char* value);
    static void onAuthCommandReceivedCallback(const char* value);
    static void IRAM_ATTR gpioActionCallback(const GpioAction& action, const int& pin);

    bool checkPaired();
    void checkRestartByBeacon(const int64_t& ts);
    void checkLockAction(const int64_t& ts);
    void checkDoorSensorOverride();
    void checkLockStateUpdate(const int64_t& ts, const uint8_t& queryCommands);
    void checkQueries(const int64_t& ts, const uint8_t& queryCommands);

    void onOfficialUpdateReceived(const char* topic, const char* value);
    void updateConfigBool(JsonDocument& jsonResult, const char* key, const char* value, uint8_t current, Nuki::CmdResult& cmdResult, std::function<Nuki::CmdResult(bool)> setter);
    void updateConfigInt(JsonDocument& jsonResult, const char* key, const char* value, int min, int max, int current, Nuki::CmdResult& cmdResult, std::function<Nuki::CmdResult(int)> setter);
    void executeConfigUpdate(const char* value);
    void publishKeypadCache();
    void onGpioActionReceived(const GpioAction& action);
    void checkGpioAction();

    bool updateKeyTurnerState();
    void updateBatteryState();
    void applyLogEnabled();
    void updateGeneralStatistics();
    void updateBuiltinNetwork();
    void applyBuiltinAction();
    void publishWifiScan();
    void updateDoorSensorConfig();
    void applyDoorSensorConfig();
    void updateDailyStatistics(bool retrieved);
    void applyKeypadConfig();
    void applyFingerprintAction();
    void updateConfig();
    void updateDebug();
    bool retrieveMissingLogEntries(std::list<NukiLock::LogEntry>& log);
    void waitForLogEntries(uint32_t count);
    void postponeBleWatchdog();
    bool updateTime();

    void updateGpioOutputs();
    void updateStatusLed();

    void readConfig();
    void readAdvancedConfig();

    std::string _deviceName;
    NukiDeviceId* _deviceId = nullptr;
    NukiLock::NukiLock _nukiLock;
    BleScanner::Scanner* _bleScanner = nullptr;
    NukiNetworkLock* _network = nullptr;
    NukiOfficial* _nukiOfficial = nullptr;
    Gpio* _gpio = nullptr;
    NukiRetryHandler* _nukiRetryHandler = nullptr;
    int64_t _lastStateQueryOkTs = 0;
    bool _authEntriesRead = false;
    uint16_t _authCountByType[7] = {0};

    Preferences* _preferences;
    int _intervalLockstate = 0; // seconds
    int _intervalHybridLockstate = 0; // seconds
    int _intervalBattery = 0; // seconds
    int _intervalConfig = 60 * 60; // seconds
    int _intervalKeypad = 0; // seconds
    int _restartBeaconTimeout = 0; // seconds
    bool _publishAuthData = false;
    bool _clearAuthData = false;
    bool _checkKeypadCodes = false;
    int _invalidCount = 0;
    int64_t _lastCodeCheck = 0;
    std::vector<uint16_t> _keypadCodeIds;
    std::vector<uint32_t> _keypadCodes;
    std::vector<uint8_t> _timeControlIds;
    std::vector<uint32_t> _authIds;

    NukiLock::KeyTurnerState _lastKeyTurnerState;
    NukiLock::KeyTurnerState _keyTurnerState;

    NukiLock::BatteryReport _batteryReport;
    NukiLock::BatteryReport _lastBatteryReport;

    NukiLock::LockAction _offCommand = (NukiLock::LockAction)0xff;

    NukiLock::Config _nukiConfig = {0};
    NukiLock::AdvancedConfig _nukiAdvancedConfig = {0};
    bool _nukiConfigValid = false;
    bool _nukiAdvancedConfigValid = false;
    bool _hassEnabled = false;
    bool _hassSetupCompleted = false;
    bool _disableNonJSON = false;
    bool _pairedAsApp = false;
    bool _paired = false;
    bool _statusUpdated = false;
    int _newSignal = 0;
    bool _hasKeypad = false;
    bool _forceDoorsensor = false;
    bool _forceKeypad = false;
    bool _keypadEnabled = false;
    // A keypad settings change waiting for the device task: the text, and the flag set after it.
    char _pendingKeypadConfig[160] = {0};
    std::atomic_bool _hasPendingKeypadConfig{false};
    // A request to switch the activity log: -1 none, 0 off, 1 on.
    std::atomic_int _pendingLogEnabled{-1};
    char _pendingBuiltinAction[360] = {0};
    std::atomic_bool _hasPendingBuiltinAction{false};
    char _pendingDoorSensorConfig[160] = {0};
    std::atomic_bool _hasPendingDoorSensorConfig{false};
    char _pendingFingerprintAction[200] = {0};
    std::atomic_bool _hasPendingFingerprintAction{false};
    bool _forceId = false;
    bool _isUltra = false;
    bool _isDebugging = false;
    bool _hasConnected = false;
    bool _mqttWasReady = false;
    uint _maxKeypadCodeCount = 0;
    uint _maxTimeControlEntryCount = 0;
    uint _maxAuthEntryCount = 0;
    uint8_t _restartController = 0;
    int _nrOfRetries = 0;
    int _retryDelay = 0;
    int _retryConfigCount = 0;
    int _retryLockstateCount = 0;
    int _rssiPublishInterval = 0;
    int64_t _statusUpdatedTs = 0;
    int64_t _nextRetryTs = 0;
    int64_t _nextLockStateUpdateTs = 0;
    int64_t _nextStatusPollTs = 0;
    int64_t _nextBatteryReportTs = 0;
    int64_t _nextConfigUpdateTs = 0;
    int64_t _waitAuthLogUpdateTs = 0;
    int64_t _waitKeypadUpdateTs = 0;
    uint8_t _keypadBlankReads = 0;
    int64_t _waitFingerprintUpdateTs = 0;
    // Older locks refuse the statistics requests: after one refusal they are not asked again.
    bool _generalStatisticsSupported = true;
    // Only locks with built-in Wi-Fi answer these; one refusal ends the asking until restart.
    bool _builtinNetworkSupported = true;
    int64_t _waitWifiScanTs = 0;
    bool _dailyStatisticsSupported = true;
    int64_t _waitDailyStatisticsTs = 0;
    int64_t _waitTimeControlUpdateTs = 0;
    int64_t _waitAuthUpdateTs = 0;
    int64_t _nextTimeUpdateTs = 0;
    int64_t _nextKeypadUpdateTs = 0;
    int64_t _nextRssiTs = 0;
    int64_t _lastRssi = 0;
    int64_t _disableBleWatchdogTs = 0;
    uint32_t _aclPrefs[17] = {0};
    uint32_t _basicLockConfigaclPrefs[16];
    uint32_t _advancedLockConfigaclPrefs[26];
    std::string _firmwareVersion = "";
    std::string _hardwareVersion = "";
    DoorSensorOverride _requestDoorSensorOverride = DoorSensorOverride::NoOverride;
    volatile NukiLock::LockAction _nextLockAction = (NukiLock::LockAction)0xff;
    std::list<NukiLock::KeypadEntry> _keypadEntriesCache;
    std::list<NukiLock::TimeControlEntry> _timeControlEntriesCache;
    std::list<NukiLock::AuthorizationEntry> _authEntriesCache;
    volatile uint8_t _requestedUpdates = 0;
    std::vector<std::pair<uint16_t, int64_t>> _keypadDeleted;
    bool _keypadCacheDirty = false;
    int64_t _nextCachePublishTs = 0;
    QueueHandle_t _commandQueue = nullptr;
    NukiConnectionHold _connectionHold;
    GpioAction gpioAction = GpioAction::None;
    std::vector<uint8_t> _pinsHighWhenDoorOpen;
    std::vector<uint8_t> _pinsHighWhenDoorClosed;

    char* _buffer;
    const size_t _bufferSize;
};
