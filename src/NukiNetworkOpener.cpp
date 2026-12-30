#include <algorithm>
#include "NukiNetworkOpener.h"
#include "NukiJson.h"
#include "PsramJsonAllocator.h"
#include "Arduino.h"
#include "MqttTopics.h"
#include "PreferencesKeys.h"
#include "util/StringUtil.h"
#include "Logger.h"
#include "TaskWake.h"
#include "Config.h"
#include <ArduinoJson.h>
#include "hal/wdt_hal.h"
#include "util/NukiHelper.h"
#include "util/NukiOpenerHelper.h"

NukiNetworkOpener::NukiNetworkOpener(NukiNetwork* network, Preferences* preferences, char* buffer, size_t bufferSize)
    : NukiNetworkEntries(network, preferences, buffer, bufferSize, preference_nuki_id_opener, "/opener", "Opener")
{
    _nukiPublisher = new NukiPublisher(network, _mqttPath);

    memset(_authName, 0, sizeof(_authName));
    _authName[0] = '\0';

    _network->registerMqttReceiver(this);
}

void NukiNetworkOpener::initialize()
{
    if (_preferences->getBool(preference_save_log_num, false)) {
        _lastRollingLog = _preferences->getInt(preference_opener_log_num, 0);
        _saveLogEnabled = true;
    }
    _publishAuthData = _preferences->getBool(preference_publish_authdata, false);

    String mqttPath = _preferences->getString(preference_mqtt_lock_path, "");
    mqttPath.concat("/opener");
    copyBounded(_mqttPath, mqttPath, sizeof(_mqttPath), "MQTT opener path");

    _haEnabled = _preferences->getString(preference_mqtt_hass_discovery, "") != "";
    _disableNonJSON = _preferences->getBool(preference_disable_non_json, false);

    _network->initTopic(_mqttPath, mqtt_topic_lock_action, "--");
    _network->subscribe(_mqttPath, mqtt_topic_lock_action);
    _network->initTopic(_mqttPath, mqtt_topic_config_action, "--");
    _network->subscribe(_mqttPath, mqtt_topic_config_action);

    _network->initTopic(_mqttPath, mqtt_topic_query_keypad, "0");
    _network->initTopic(_mqttPath, mqtt_topic_query_config, "0");
    _network->initTopic(_mqttPath, mqtt_topic_query_lockstate, "0");
    _network->initTopic(_mqttPath, mqtt_topic_connection_hold, "0");
    _network->initTopic(_mqttPath, mqtt_topic_query_battery, "0");
    _network->initTopic(_mqttPath, mqtt_topic_lock_binary_ring, "standby");
    _network->initTopic(_mqttPath, mqtt_topic_lock_ring, "standby");
    _network->subscribe(_mqttPath, mqtt_topic_query_config);
    _network->subscribe(_mqttPath, mqtt_topic_query_lockstate);
    _network->subscribe(_mqttPath, mqtt_topic_connection_hold);
    _network->subscribe(_mqttPath, mqtt_topic_query_battery);
    _network->initTopic(_mqttPath, mqtt_topic_lock_log_enabled_action, "--");
    _network->subscribe(_mqttPath, mqtt_topic_lock_log_enabled_action);

    _network->initTopic(_mqttPath, mqtt_topic_keypad_json_action, "--");
    _network->initTopic(_mqttPath, mqtt_topic_keypad_config_action, "--");
    _network->initTopic(_mqttPath, mqtt_topic_keypad_fingerprint_action, "--");
    _network->initTopic(_mqttPath, mqtt_topic_lock_log_rolling, "");
    _network->initTopic(_mqttPath, mqtt_topic_timecontrol_action, "--");
    _network->initTopic(_mqttPath, mqtt_topic_auth_action, "--");
    _network->initTopic(_mqttPath, mqtt_topic_lock_retry, "0");

    _network->removeTopic(_mqttPath, mqtt_topic_config_action_command_result);
    _network->removeTopic(_mqttPath, mqtt_topic_keypad_command_result);
    _network->removeTopic(_mqttPath, mqtt_topic_keypad_json_command_result);
    _network->removeTopic(_mqttPath, mqtt_topic_timecontrol_command_result);
    _network->removeTopic(_mqttPath, mqtt_topic_auth_command_result);
    _network->removeTopic(_mqttPath, mqtt_topic_query_lockstate_command_result);
    _network->removeTopic(_mqttPath, mqtt_topic_lock_completionStatus);
    _network->removeTopic(_mqttPath, mqtt_topic_lock_action_command_result);

    if(_disableNonJSON)
    {
        _network->removeTopic(_mqttPath, mqtt_topic_keypad_command_action);
        _network->removeTopic(_mqttPath, mqtt_topic_keypad_command_id);
        _network->removeTopic(_mqttPath, mqtt_topic_keypad_command_name);
        _network->removeTopic(_mqttPath, mqtt_topic_keypad_command_code);
        _network->removeTopic(_mqttPath, mqtt_topic_keypad_command_enabled);
        _network->removeTopic(_mqttPath, mqtt_topic_config_button_enabled);
        _network->removeTopic(_mqttPath, mqtt_topic_config_led_enabled);
        _network->removeTopic(_mqttPath, mqtt_topic_config_sound_level);
        _network->removeTopic(_mqttPath, mqtt_topic_keypad_command_result);
        _network->removeTopic(_mqttPath, mqtt_topic_battery_level);
        _network->removeTopic(_mqttPath, mqtt_topic_battery_critical);
        _network->removeTopic(_mqttPath, mqtt_topic_battery_charging);
        _network->removeTopic(_mqttPath, mqtt_topic_battery_voltage);
        _network->removeTopic(_mqttPath, mqtt_topic_battery_keypad_critical);
        _network->removeTopic(_mqttPath, mqtt_topic_keypad_info_json);
        _network->removeTopic(_mqttPath, mqtt_topic_keypad_config_json);
        _network->removeTopic(_mqttPath, mqtt_topic_keypad_fingerprints_json);
    }

    if(!_preferences->getBool(preference_conf_info_enabled, true))
    {
        _network->removeTopic(_mqttPath, mqtt_topic_config_basic_json);
        _network->removeTopic(_mqttPath, mqtt_topic_config_advanced_json);
        _network->removeTopic(_mqttPath, mqtt_topic_config_button_enabled);
        _network->removeTopic(_mqttPath, mqtt_topic_config_led_enabled);
        _network->removeTopic(_mqttPath, mqtt_topic_config_led_brightness);
        _network->removeTopic(_mqttPath, mqtt_topic_config_auto_unlock);
        _network->removeTopic(_mqttPath, mqtt_topic_config_auto_lock);
        _network->removeTopic(_mqttPath, mqtt_topic_config_single_lock);
    }

    if(_preferences->getBool(preference_keypad_control_enabled, false))
    {
        if(!_disableNonJSON)
        {
            _network->initTopic(_mqttPath, mqtt_topic_keypad_command_action, "--");
            _network->initTopic(_mqttPath, mqtt_topic_keypad_command_id, "0");
            _network->initTopic(_mqttPath, mqtt_topic_keypad_command_name, "--");
            _network->initTopic(_mqttPath, mqtt_topic_keypad_command_code, "000000");
            _network->initTopic(_mqttPath, mqtt_topic_keypad_command_enabled, "1");
            _network->subscribe(_mqttPath, mqtt_topic_keypad_command_action);
            _network->subscribe(_mqttPath, mqtt_topic_keypad_command_id);
            _network->subscribe(_mqttPath, mqtt_topic_keypad_command_name);
            _network->subscribe(_mqttPath, mqtt_topic_keypad_command_code);
            _network->subscribe(_mqttPath, mqtt_topic_keypad_command_enabled);
        }

        _network->subscribe(_mqttPath, mqtt_topic_query_keypad);
        _network->subscribe(_mqttPath, mqtt_topic_keypad_json_action);
        _network->subscribe(_mqttPath, mqtt_topic_keypad_config_action);
        _network->subscribe(_mqttPath, mqtt_topic_keypad_fingerprint_action);
    }

    if(_preferences->getBool(preference_timecontrol_control_enabled, false))
    {
        _network->subscribe(_mqttPath, mqtt_topic_timecontrol_action);
    }

    if(_preferences->getBool(preference_auth_control_enabled))
    {
        _network->subscribe(_mqttPath, mqtt_topic_auth_action);
    }

    _network->subscribe(_mqttPath, mqtt_topic_lock_log_rolling_last);
}

void NukiNetworkOpener::update()
{
    wdt_hal_context_t rtc_wdt_ctx = RWDT_HAL_CONTEXT_DEFAULT();
    wdt_hal_write_protect_disable(&rtc_wdt_ctx);
    wdt_hal_feed(&rtc_wdt_ctx);
    wdt_hal_write_protect_enable(&rtc_wdt_ctx);

    if(_resetRingStateTs != 0 && espMillis() >= _resetRingStateTs)
    {
        _resetRingStateTs = 0;
        _nukiPublisher->publishString(mqtt_topic_lock_binary_ring, "standby", true);
        _nukiPublisher->publishString(mqtt_topic_lock_ring, "standby", true);
    }
}

void NukiNetworkOpener::onMqttDataReceived(const char* topic, byte* payload, const unsigned int length)
{
    char* data = (char*)payload;
    // Whatever arrived (an action, a query, a command): the nuki task takes it up now
    nukiTaskWake.wake();

    if(_network->mqttRecentlyConnected() && _network->pathEquals(_mqttPath, mqtt_topic_lock_action, topic))
    {
        if(strcmp(data, "") != 0 &&
                strcmp(data, "--") != 0 &&
                strcmp(data, "ack") != 0 &&
                strcmp(data, "unknown_action") != 0 &&
                strcmp(data, "denied") != 0 &&
                strcmp(data, "error") != 0 &&
                strcmp(data, "ignored") != 0)
        {
            Log->println("MQTT recently connected, ignoring opener action.");
            _nukiPublisher->publishString(mqtt_topic_lock_action, "ignored", false);
        }
        return;
    }

    if(comparePrefixedPath(topic, mqtt_topic_lock_log_rolling_last) && !_saveLogEnabled)
    {
        _lastRollingLogReceived = true;

        if(strcmp(data, "") == 0 ||
                strcmp(data, "--") == 0)
        {
            return;
        }

        if(atoi(data) > 0 && atoi(data) > _lastRollingLog)
        {
            _lastRollingLog = atoi(data);
        }
    }

    if(comparePrefixedPath(topic, mqtt_topic_lock_action))
    {
        if(strcmp(data, "") == 0 ||
                strcmp(data, "--") == 0 ||
                strcmp(data, "ack") == 0 ||
                strcmp(data, "unknown_action") == 0 ||
                strcmp(data, "denied") == 0 ||
                strcmp(data, "error") == 0 ||
                strcmp(data, "ignored") == 0)
        {
            return;
        }

        Log->print("Opener action received: ");
        Log->println(data);
        LockActionResult lockActionResult = LockActionResult::Failed;
        if(_lockActionReceivedCallback != NULL)
        {
            lockActionResult = _lockActionReceivedCallback(data);
        }

        switch(lockActionResult)
        {
        case LockActionResult::Success:
            _nukiPublisher->publishString(mqtt_topic_lock_action, "ack", false);
            break;
        case LockActionResult::UnknownAction:
            _nukiPublisher->publishString(mqtt_topic_lock_action, "unknown_action", false);
            break;
        case LockActionResult::AccessDenied:
            _nukiPublisher->publishString(mqtt_topic_lock_action, "denied", false);
            break;
        case LockActionResult::Failed:
            _nukiPublisher->publishString(mqtt_topic_lock_action, "error", false);
            break;
        }
    }

    if(!_disableNonJSON)
    {
        if(comparePrefixedPath(topic, mqtt_topic_keypad_command_action))
        {
            if(_keypadCommandReceivedReceivedCallback != nullptr)
            {
                if(strcmp(data, "--") == 0)
                {
                    return;
                }

                _keypadCommandReceivedReceivedCallback(data, _keypadCommandId, _keypadCommandName, _keypadCommandCode, _keypadCommandEnabled);

                _keypadCommandId = 0;
                _keypadCommandName = "--";
                _keypadCommandCode = "000000";
                _keypadCommandEnabled = 1;

                if(strcmp(data, "--") != 0)
                {
                    _nukiPublisher->publishString(mqtt_topic_keypad_command_action, "--", true);
                }
                _nukiPublisher->publishInt(mqtt_topic_keypad_command_id, _keypadCommandId, true);
                _nukiPublisher->publishString(mqtt_topic_keypad_command_name, _keypadCommandName, true);
                _nukiPublisher->publishString(mqtt_topic_keypad_command_code, _keypadCommandCode, true);
                _nukiPublisher->publishInt(mqtt_topic_keypad_command_enabled, _keypadCommandEnabled, true);
            }
        }
        else if(comparePrefixedPath(topic, mqtt_topic_keypad_command_id))
        {
            _keypadCommandId = atoi(data);
        }
        else if(comparePrefixedPath(topic, mqtt_topic_keypad_command_name))
        {
            _keypadCommandName = data;
        }
        else if(comparePrefixedPath(topic, mqtt_topic_keypad_command_code))
        {
            _keypadCommandCode = data;
        }
        else if(comparePrefixedPath(topic, mqtt_topic_keypad_command_enabled))
        {
            _keypadCommandEnabled = atoi(data);
        }
    }

    if(comparePrefixedPath(topic, mqtt_topic_connection_hold) && strcmp(data, "0") != 0 && strcmp(data, "") != 0)
    {
        // Seconds to keep the bluetooth connection open from now on; answered with 0 like a query
        char* end = nullptr;
        const long seconds = strtol(data, &end, 10);
        if(end != data && seconds > 0)
        {
            _connectionHoldSeconds = seconds > 3600 ? 3600 : (int)seconds;
        }
        _nukiPublisher->publishInt(mqtt_topic_connection_hold, 0, true);
    }

    if(comparePrefixedPath(topic, mqtt_topic_query_config) && strcmp(data, "1") == 0)
    {
        _queryCommands = _queryCommands | QUERY_COMMAND_CONFIG;
        _nukiPublisher->publishInt(mqtt_topic_query_config, 0, true);
    }
    else if(comparePrefixedPath(topic, mqtt_topic_query_lockstate) && strcmp(data, "1") == 0)
    {
        _queryCommands = _queryCommands | QUERY_COMMAND_LOCKSTATE;
        _nukiPublisher->publishInt(mqtt_topic_query_lockstate, 0, true);
    }
    else if(comparePrefixedPath(topic, mqtt_topic_query_keypad) && strcmp(data, "1") == 0)
    {
        _queryCommands = _queryCommands | QUERY_COMMAND_KEYPAD;
        _nukiPublisher->publishInt(mqtt_topic_query_keypad, 0, true);
    }
    else if(comparePrefixedPath(topic, mqtt_topic_query_battery) && strcmp(data, "1") == 0)
    {
        _queryCommands = _queryCommands | QUERY_COMMAND_BATTERY;
        _nukiPublisher->publishInt(mqtt_topic_query_battery, 0, true);
    }

    if(comparePrefixedPath(topic, mqtt_topic_config_action))
    {
        if(strcmp(data, "") == 0 || strcmp(data, "--") == 0)
        {
            return;
        }

        if(_configUpdateReceivedCallback != NULL)
        {
            _configUpdateReceivedCallback(data);
        }

        _nukiPublisher->publishString(mqtt_topic_config_action, "--", true);
    }

    if(comparePrefixedPath(topic, mqtt_topic_keypad_fingerprint_action))
    {
        if(strcmp(data, "") == 0 || strcmp(data, "--") == 0)
        {
            return;
        }

        if(_fingerprintActionReceivedCallback != NULL)
        {
            _fingerprintActionReceivedCallback(data);
        }

        _nukiPublisher->publishString(mqtt_topic_keypad_fingerprint_action, "--", true);
    }

    if(comparePrefixedPath(topic, mqtt_topic_lock_log_enabled_action))
    {
        if(strcmp(data, "") == 0 || strcmp(data, "--") == 0)
        {
            return;
        }

        if(_logEnabledReceivedCallback != NULL)
        {
            _logEnabledReceivedCallback(data);
        }

        _nukiPublisher->publishString(mqtt_topic_lock_log_enabled_action, "--", true);
    }

    if(comparePrefixedPath(topic, mqtt_topic_keypad_config_action))
    {
        if(strcmp(data, "") == 0 || strcmp(data, "--") == 0)
        {
            return;
        }

        if(_keypadConfigReceivedCallback != NULL)
        {
            _keypadConfigReceivedCallback(data);
        }

        _nukiPublisher->publishString(mqtt_topic_keypad_config_action, "--", true);
    }

    if(comparePrefixedPath(topic, mqtt_topic_keypad_json_action))
    {
        if(strcmp(data, "") == 0 || strcmp(data, "--") == 0)
        {
            return;
        }

        if(_keypadJsonCommandReceivedReceivedCallback != NULL)
        {
            _keypadJsonCommandReceivedReceivedCallback(data);
        }

        _nukiPublisher->publishString(mqtt_topic_keypad_json_action, "--", true);
    }

    if(comparePrefixedPath(topic, mqtt_topic_timecontrol_action))
    {
        if(strcmp(data, "") == 0 || strcmp(data, "--") == 0)
        {
            return;
        }

        if(_timeControlCommandReceivedReceivedCallback != NULL)
        {
            _timeControlCommandReceivedReceivedCallback(data);
        }

        _nukiPublisher->publishString(mqtt_topic_timecontrol_action, "--", true);
    }

    if(comparePrefixedPath(topic, mqtt_topic_auth_action))
    {
        if(strcmp(data, "") == 0 || strcmp(data, "--") == 0)
        {
            return;
        }

        if(_authCommandReceivedReceivedCallback != NULL)
        {
            _authCommandReceivedReceivedCallback(data);
        }

        _nukiPublisher->publishString(mqtt_topic_auth_action, "--", true);
    }
}

void NukiNetworkOpener::publishKeyTurnerState(const NukiOpener::OpenerState& keyTurnerState, const NukiOpener::OpenerState& lastKeyTurnerState)
{
    char str[50];
    memset(&str, 0, sizeof(str));

    JsonDocument json;
    JsonDocument jsonBattery;

    lockstateToString(keyTurnerState.lockState, str);

    if(_firstTunerStatePublish || keyTurnerState.lockState != lastKeyTurnerState.lockState || keyTurnerState.nukiState != lastKeyTurnerState.nukiState)
    {
        _nukiPublisher->publishString(mqtt_topic_lock_state, str, true);

        if(_haEnabled)
        {
            publishState(keyTurnerState);
        }
    }

    json["lock_state"] = str;

    if(keyTurnerState.nukiState == NukiOpener::State::ContinuousMode)
    {
        _nukiPublisher->publishString(mqtt_topic_lock_continuous_mode, "on", true);
        json["continuous_mode"] = 1;
    }
    else
    {
        _nukiPublisher->publishString(mqtt_topic_lock_continuous_mode, "off", true);
        json["continuous_mode"] = 0;
    }

    memset(&str, 0, sizeof(str));
    triggerToString(keyTurnerState.trigger, str);

    if(_firstTunerStatePublish || keyTurnerState.trigger != lastKeyTurnerState.trigger)
    {
        _nukiPublisher->publishString(mqtt_topic_lock_trigger, str, true);
    }

    json["trigger"] = str;

    json["ringToOpenTimer"] = keyTurnerState.ringToOpenTimer != 255 ? keyTurnerState.ringToOpenTimer : 0;
    char curTime[20];
    snprintf(curTime, sizeof(curTime), "%04d-%02d-%02d %02d:%02d:%02d", keyTurnerState.currentTimeYear, keyTurnerState.currentTimeMonth, keyTurnerState.currentTimeDay, keyTurnerState.currentTimeHour, keyTurnerState.currentTimeMinute, keyTurnerState.currentTimeSecond);
    json["currentTime"] = curTime;
    json["timeZoneOffset"] = keyTurnerState.timeZoneOffset;

    lockactionToString(keyTurnerState.lastLockAction, str);

    if(_firstTunerStatePublish || keyTurnerState.lastLockAction != lastKeyTurnerState.lastLockAction)
    {
        _nukiPublisher->publishString(mqtt_topic_lock_last_lock_action, str, true);
    }

    json["last_lock_action"] = str;

    memset(&str, 0, sizeof(str));
    triggerToString(keyTurnerState.lastLockActionTrigger, str);
    json["last_lock_action_trigger"] = str;

    memset(&str, 0, sizeof(str));
    completionStatusToString(keyTurnerState.lastLockActionCompletionStatus, str);

    if(_firstTunerStatePublish || keyTurnerState.lastLockActionCompletionStatus != lastKeyTurnerState.lastLockActionCompletionStatus)
    {
        _nukiPublisher->publishString(mqtt_topic_lock_completionStatus, str, true);
    }

    json["lock_completion_status"] = str;

    bool critical = (keyTurnerState.criticalBatteryState & 1);
    jsonBattery["critical"] = critical ? "1" : "0";

    if((_firstTunerStatePublish || keyTurnerState.criticalBatteryState != lastKeyTurnerState.criticalBatteryState) && !_disableNonJSON)
    {
        _nukiPublisher->publishBool(mqtt_topic_battery_critical, critical, true);
    }

    bool keypadCritical = keyTurnerState.accessoryBatteryState != 255 ? ((keyTurnerState.accessoryBatteryState & 1) == 1 ? (keyTurnerState.accessoryBatteryState & 3) == 3 : false) : false;
    jsonBattery["keypadCritical"] = keypadCritical ? "1" : "0";

    if((_firstTunerStatePublish || keyTurnerState.accessoryBatteryState != lastKeyTurnerState.accessoryBatteryState) && !_disableNonJSON)
    {
        _nukiPublisher->publishBool(mqtt_topic_battery_keypad_critical, keypadCritical, true);
    }

    json["auth_id"] = _authId;
    json["auth_name"] = _authName;

    serializeJson(json, _buffer, _bufferSize);
    _nukiPublisher->publishString(mqtt_topic_lock_json, _buffer, true);

    serializeJson(jsonBattery, _buffer, _bufferSize);
    _nukiPublisher->publishString(mqtt_topic_battery_basic_json, _buffer, true);

    _firstTunerStatePublish = false;
}

void NukiNetworkOpener::publishRing(const bool locked)
{
    if(locked)
    {
        _nukiPublisher->publishString(mqtt_topic_lock_ring, "ringlocked", true);
    }
    else
    {
        _nukiPublisher->publishString(mqtt_topic_lock_ring, "ring", true);
    }

    _nukiPublisher->publishString(mqtt_topic_lock_binary_ring, "ring", true);
    _resetRingStateTs = espMillis() + 2000;
    _lastRingTs = espMillis();
    time(&_lastRingTime);
}

const int64_t NukiNetworkOpener::lastRingTs() const
{
    return _lastRingTs;
}

const time_t NukiNetworkOpener::lastRingTime() const
{
    return _lastRingTime;
}

void NukiNetworkOpener::publishState(NukiOpener::OpenerState lockState)
{
    if(lockState.nukiState == NukiOpener::State::ContinuousMode)
    {
        _nukiPublisher->publishString(mqtt_topic_lock_ha_state, "unlocked", true);
        _nukiPublisher->publishString(mqtt_topic_lock_binary_state, "unlocked", true);
    }
    else
    {
        switch (lockState.lockState)
        {
        case NukiOpener::LockState::Locked:
            _nukiPublisher->publishString(mqtt_topic_lock_ha_state, "locked", true);
            _nukiPublisher->publishString(mqtt_topic_lock_binary_state, "locked", true);
            break;
        case NukiOpener::LockState::RTOactive:
            _nukiPublisher->publishString(mqtt_topic_lock_ha_state, "unlocked", true);
            _nukiPublisher->publishString(mqtt_topic_lock_binary_state, "unlocked", true);
            break;
        case NukiOpener::LockState::Open:
            _nukiPublisher->publishString(mqtt_topic_lock_ha_state, "open", true);
            _nukiPublisher->publishString(mqtt_topic_lock_binary_state, "unlocked", true);
            break;
        case NukiOpener::LockState::Opening:
            _nukiPublisher->publishString(mqtt_topic_lock_ha_state, "opening", true);
            _nukiPublisher->publishString(mqtt_topic_lock_binary_state, "unlocked", true);
            break;
        case NukiOpener::LockState::Undefined:
        case NukiOpener::LockState::Uncalibrated:
            _nukiPublisher->publishString(mqtt_topic_lock_ha_state, "jammed", true);
            break;
        default:
            break;
        }
    }
}

void NukiNetworkOpener::republishState()
{
    _firstTunerStatePublish = true;
}

void NukiNetworkOpener::publishAvailability(const bool available)
{
    _nukiPublisher->publishString(mqtt_topic_lock_availability, available ? "online" : "offline", true);
}

void NukiNetworkOpener::publishAuthorizationInfo(const std::list<NukiOpener::LogEntry>& logEntries, bool latest)
{
    char str[50];
    char authName[33];
    uint32_t authIndex = 0;

    PsramJsonAllocator allocator;
    JsonDocument json(&allocator);

    if(_lastRollingLog == 0 && (_lastRollingLogReceived || espMillis() >= 60000))
    {
        for(const auto& log : logEntries)
        {
            if(log.index > _lastRollingLog)
            {
                _lastRollingLog = log.index;
            }
        }
        _nukiPublisher->publishInt(mqtt_topic_lock_log_rolling_last, _lastRollingLog, true);
        if (_saveLogEnabled) {
            _preferences->putInt(preference_opener_log_num, _lastRollingLog);
        }
    }

    for(const auto& log : logEntries)
    {
        memset(authName, 0, sizeof(authName));
        authName[0] = '\0';

        if((log.loggingType == NukiOpener::LoggingType::LockAction || log.loggingType == NukiOpener::LoggingType::KeypadAction))
        {
            int sizeName = sizeof(log.name);
            memcpy(authName, log.name, sizeName);
            if(authName[sizeName - 1] != '\0')
            {
                authName[sizeName] = '\0';
            }
            replaceInvalidUtf8(authName);

            if(log.index > authIndex)
            {
                authIndex = log.index;
                _authId = log.authId;
                memset(_authName, 0, sizeof(_authName));
                memcpy(_authName, authName, sizeof(authName));

                if(authName[sizeName - 1] != '\0' && _authEntries.count(_authId) > 0)
                {
                    memset(_authName, 0, sizeof(_authName));
                    strncpy(_authName, _authEntries[_authId].c_str(), sizeof(_authName) - 1);
                }
            }
        }

        auto entry = json.add<JsonVariant>();

        entry["index"] = log.index;
        entry["authorizationId"] = log.authId;
        entry["authorizationName"] = _authName;

        if(entry["authorizationName"].as<String>().length() == 0 && _authEntries.count(log.authId) > 0)
        {
            entry["authorizationName"] = _authEntries[log.authId];
        }

        entry["timeYear"] = log.timeStampYear;
        entry["timeMonth"] = log.timeStampMonth;
        entry["timeDay"] = log.timeStampDay;
        entry["timeHour"] = log.timeStampHour;
        entry["timeMinute"] = log.timeStampMinute;
        entry["timeSecond"] = log.timeStampSecond;

        memset(str, 0, sizeof(str));
        loggingTypeToString(log.loggingType, str);
        entry["type"] = str;

        switch(log.loggingType)
        {
        case NukiOpener::LoggingType::LockAction:
            memset(str, 0, sizeof(str));
            NukiOpener::lockactionToString((NukiOpener::LockAction)log.data[0], str);
            entry["action"] = str;

            memset(str, 0, sizeof(str));
            NukiOpener::triggerToString((NukiOpener::Trigger)log.data[1], str);
            entry["trigger"] = str;

            // Bit 2 of the entry's flags: done by tapping a phone on a Keypad 2 NFC.
            if(log.data[2] & 0x04)
            {
                entry["nfc"] = true;
            }

            memset(str, 0, sizeof(str));
            NukiOpener::completionStatusToString((NukiOpener::CompletionStatus)log.data[3], str);

            if (strcmp(str, "undefined") == 0)
            {
                itoa(log.data[3], str, 10);
            }

            entry["completionStatus"] = str;
            break;
        case NukiOpener::LoggingType::KeypadAction:
            memset(str, 0, sizeof(str));
            NukiOpener::lockactionToString((NukiOpener::LockAction)log.data[0], str);
            entry["action"] = str;

            switch(log.data[1])
            {
            case 0:
                entry["trigger"] = "arrowkey";
                break;
            case 1:
                entry["trigger"] = "code";
                break;
            case 2:
                entry["trigger"] = "fingerprint";
                break;
            default:
                entry["trigger"] = "Unknown";
                break;
            }

            memset(str, 0, sizeof(str));

            if(log.data[2] == (uint8_t)NukiOpener::LogEntryCompletionStatus::NotAuthorized)
            {
                entry["completionStatus"] = "notAuthorized";
            }
            else if (log.data[2] == (uint8_t)NukiOpener::LogEntryCompletionStatus::InvalidCode)
            {
                entry["completionStatus"] = "invalidCode";
            }
            else if (log.data[2] == (uint8_t)NukiOpener::LogEntryCompletionStatus::InvalidFingerprint)
            {
                entry["completionStatus"] = "invalidFingerprint";
            }
            else
            {
                NukiOpener::completionStatusToString((NukiOpener::CompletionStatus)log.data[2], str);
                entry["completionStatus"] = str;
            }

            entry["codeId"] = 256U*log.data[4]+log.data[3];
            break;
        case NukiOpener::LoggingType::FirmwareUpdate:
            snprintf(str, sizeof(str), "%d.%d.%d", log.data[0], log.data[1], log.data[2]);
            entry["firmwareVersion"] = str;
            break;
        case NukiOpener::LoggingType::DoorbellRecognition:
            switch(log.data[0] & 3)
            {
            case 0:
                entry["mode"] = "None";
                break;
            case 1:
                entry["mode"] = "RTO";
                break;
            case 2:
                entry["mode"] = "CM";
                break;
            default:
                entry["mode"] = "Unknown";
                break;
            }

            switch(log.data[1])
            {
            case 0:
                entry["source"] = "Doorbell";
                break;
            case 1:
                entry["source"] = "Timecontrol";
                break;
            case 2:
                entry["source"] = "App";
                break;
            case 3:
                entry["source"] = "Button";
                break;
            case 4:
                entry["source"] = "Fob";
                break;
            case 5:
                entry["source"] = "Bridge";
                break;
            case 6:
                entry["source"] = "Keypad";
                break;
            default:
                entry["source"] = "Unknown";
                break;
            }

            entry["geofence"] = log.data[2] == 1 ? "active" : "inactive";
            entry["doorbellSuppression"] = log.data[3] == 1 ? "active" : "inactive";
            entry["soundId"] = log.data[4];
            memset(str, 0, sizeof(str));
            NukiOpener::completionStatusToString((NukiOpener::CompletionStatus)log.data[5], str);
            entry["completionStatus"] = str;
            entry["codeId"] = 256U*log.data[7]+log.data[6];
            break;
        }

        if(log.index > _lastRollingLog && !(_lastRollingLog == 0 && !_lastRollingLogReceived && espMillis() < 60000))
        {
            if(_publishAuthData)
            {
                serializeJson(entry, _buffer, _bufferSize);
                _nukiPublisher->publishString(mqtt_topic_lock_log_rolling, _buffer, false);
            }
            _nukiPublisher->publishInt(mqtt_topic_lock_log_rolling_last, log.index, true);

            if(log.loggingType == NukiOpener::LoggingType::FirmwareUpdate)
            {
                // Retained, so Home Assistant shows when the opener was last updated and to what.
                char time[20];
                char version[16];
                NukiJson::logTime(time, log);
                snprintf(version, sizeof(version), "%d.%d.%d", log.data[0], log.data[1], log.data[2]);
                JsonDocument update;
                update["time"] = time;
                update["firmwareVersion"] = version;
                serializeJson(update, _buffer, _bufferSize);
                _nukiPublisher->publishString(mqtt_topic_info_last_firmware_update_json, _buffer, true);
            }

            if(log.loggingType == NukiOpener::LoggingType::DoorbellRecognition && _lastRollingLog > 0)
            {
                if((log.data[0] & 3) == 0)
                {
                    Log->println("Nuki opener: Ring detected (Locked)");
                    publishRing(true);
                }
                else
                {
                    Log->println("Nuki opener: Ring detected (Open)");
                    publishRing(false);
                }
            }

            _lastRollingLog = log.index;
            if (_saveLogEnabled) {
                _preferences->putInt(preference_opener_log_num, _lastRollingLog);
            }
        }
    }

    if(!_publishAuthData)
    {
        return;
    }

    _nukiPublisher->publishJson(latest ? mqtt_topic_lock_log_latest : mqtt_topic_lock_log, json, _buffer, _bufferSize, true);

    if(authIndex > 0)
    {
        _nukiPublisher->publishUInt(mqtt_topic_lock_auth_id, _authId, true);
        _nukiPublisher->publishString(mqtt_topic_lock_auth_name, _authName, true);
    }
}

uint32_t NukiNetworkOpener::getLastRollingLog() const
{
    return _lastRollingLog;
}

void NukiNetworkOpener::clearAuthorizationInfo()
{
    _nukiPublisher->publishString(mqtt_topic_lock_log, "--", true);
    _nukiPublisher->publishString(mqtt_topic_lock_log_latest, "--", true);
    _nukiPublisher->publishUInt(mqtt_topic_lock_auth_id, 0, true);
    _nukiPublisher->publishString(mqtt_topic_lock_auth_name, "--", true);
}

void NukiNetworkOpener::publishCommandResult(const char *resultStr)
{
    _nukiPublisher->publishString(mqtt_topic_lock_action_command_result, resultStr, true);
}

void NukiNetworkOpener::publishLockstateCommandResult(const char *resultStr)
{
    _nukiPublisher->publishString(mqtt_topic_query_lockstate_command_result, resultStr, true);
}

void NukiNetworkOpener::publishKeypadInfo(const Nuki::AccessoryInfo& info)
{
    JsonDocument json;
    NukiJson::accessoryInfo(info, json.to<JsonObject>());
    serializeJson(json, _buffer, _bufferSize);
    _nukiPublisher->publishString(mqtt_topic_keypad_info_json, _buffer, true);
}

void NukiNetworkOpener::publishKeypadConfig(const Nuki::Keypad2Config& config)
{
    JsonDocument json;
    NukiJson::keypad2Config(config, json.to<JsonObject>());
    serializeJson(json, _buffer, _bufferSize);
    _nukiPublisher->publishString(mqtt_topic_keypad_config_json, _buffer, true);
}

void NukiNetworkOpener::publishKeypadConfigCommandResult(const char* result)
{
    _nukiPublisher->publishString(mqtt_topic_keypad_config_command_result, result, true);
}

void NukiNetworkOpener::setKeypadConfigReceivedCallback(void (*keypadConfigReceivedCallback)(const char*))
{
    _keypadConfigReceivedCallback = keypadConfigReceivedCallback;
}

void NukiNetworkOpener::publishFingerprints(const std::list<Nuki::FingerprintEntry>& entries)
{
    JsonDocument json;
    JsonArray list = json.to<JsonArray>();
    for(const auto& entry : entries)
    {
        NukiJson::fingerprintEntry(entry, list.add<JsonObject>());
    }
    serializeJson(json, _buffer, _bufferSize);
    _nukiPublisher->publishString(mqtt_topic_keypad_fingerprints_json, _buffer, true);
}

void NukiNetworkOpener::publishFingerprintCommandResult(const char* result)
{
    _nukiPublisher->publishString(mqtt_topic_keypad_fingerprint_command_result, result, true);
}

void NukiNetworkOpener::setFingerprintActionReceivedCallback(void (*fingerprintActionReceivedCallback)(const char*))
{
    _fingerprintActionReceivedCallback = fingerprintActionReceivedCallback;
}

void NukiNetworkOpener::publishLogEnabled(bool enabled)
{
    _nukiPublisher->publishInt(mqtt_topic_lock_log_enabled, enabled ? 1 : 0, true);
}

void NukiNetworkOpener::setLogEnabledReceivedCallback(void (*logEnabledReceivedCallback)(const char*))
{
    _logEnabledReceivedCallback = logEnabledReceivedCallback;
}

void NukiNetworkOpener::publishBatteryReport(const NukiOpener::BatteryReport& batteryReport)
{
    if(!_disableNonJSON)
    {
        _nukiPublisher->publishFloat(mqtt_topic_battery_voltage, (float)batteryReport.batteryVoltage / 1000.0, true);
    }

    char str[50];
    memset(&str, 0, sizeof(str));

    JsonDocument json;

    json["batteryVoltage"] = (float)batteryReport.batteryVoltage / 1000.0;
    json["critical"] = batteryReport.criticalBatteryState;
    lockactionToString(batteryReport.lockAction, str);
    json["lockAction"] = str;
    json["startVoltage"] = (float)batteryReport.startVoltage / 1000.0;
    json["lowestVoltage"] = (float)batteryReport.lowestVoltage / 1000.0;

    serializeJson(json, _buffer, _bufferSize);
    _nukiPublisher->publishString(mqtt_topic_battery_advanced_json, _buffer, true);
}

void NukiNetworkOpener::publishConfig(const NukiOpener::Config &config)
{
    char str[50];
    char curTime[20];
    snprintf(curTime, sizeof(curTime), "%04d-%02d-%02d %02d:%02d:%02d", config.currentTimeYear, config.currentTimeMonth, config.currentTimeDay, config.currentTimeHour, config.currentTimeMinute, config.currentTimeSecond);
    char uidString[20];
    itoa(config.nukiId, uidString, 16);

    JsonDocument json;

    memset(_nukiName, 0, sizeof(_nukiName));
    memcpy(_nukiName, config.name, sizeof(config.name));
    replaceInvalidUtf8(_nukiName);

    json["nukiID"] = uidString;
    json["name"] = _nukiName;
    //json["latitude"] = config.latitude;
    //json["longitude"] = config.longitude;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::capabilitiesToString(config.capabilities, str);
    json["capabilities"] = str;
    json["pairingEnabled"] = config.pairingEnabled;
    json["buttonEnabled"] = config.buttonEnabled;
    json["ledFlashEnabled"] = config.ledFlashEnabled;
    json["currentTime"] = curTime;
    json["timeZoneOffset"] = config.timeZoneOffset;
    json["dstMode"] = config.dstMode;
    json["hasFob"] = config.hasFob;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::fobActionToString(config.fobAction1, str);
    json["fobAction1"] = str;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::fobActionToString(config.fobAction2, str);
    json["fobAction2"] = str;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::fobActionToString(config.fobAction3, str);
    json["fobAction3"] = str;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::operatingModeToString(config.operatingMode, str);
    json["operatingMode"] = str;
    memset(str, 0, sizeof(str));
    _network->advertisingModeToString(config.advertisingMode, str);
    json["advertisingMode"] = str;
    json["hasKeypad"] = config.hasKeypad;
    json["hasKeypadV2"] = (config.hasKeypadV2 == 255 ? 0 : config.hasKeypadV2);
    json["firmwareVersion"] = std::to_string(config.firmwareVersion[0]) + "." + std::to_string(config.firmwareVersion[1]) + "." + std::to_string(config.firmwareVersion[2]);
    json["hardwareRevision"] = std::to_string(config.hardwareRevision[0]) + "." + std::to_string(config.hardwareRevision[1]);
    memset(str, 0, sizeof(str));
    _network->timeZoneIdToString(config.timeZoneId, str);
    json["timeZone"] = str;

    serializeJson(json, _buffer, _bufferSize);
    _nukiPublisher->publishString(mqtt_topic_config_basic_json, _buffer, true);

    if(!_disableNonJSON)
    {
        _nukiPublisher->publishBool(mqtt_topic_config_button_enabled, config.buttonEnabled == 1, true);
        _nukiPublisher->publishBool(mqtt_topic_config_led_enabled, config.ledFlashEnabled == 1, true);
    }

    _nukiPublisher->publishString(mqtt_topic_info_firmware_version, std::to_string(config.firmwareVersion[0]) + "." + std::to_string(config.firmwareVersion[1]) + "." + std::to_string(config.firmwareVersion[2]), true);
    _nukiPublisher->publishString(mqtt_topic_info_hardware_version, std::to_string(config.hardwareRevision[0]) + "." + std::to_string(config.hardwareRevision[1]), true);
}

void NukiNetworkOpener::publishAdvancedConfig(const NukiOpener::AdvancedConfig &config)
{
    char str[50];

    JsonDocument json;

    json["intercomID"] = config.intercomID;
    json["busModeSwitch"] = config.busModeSwitch;
    json["shortCircuitDuration"] = config.shortCircuitDuration;
    json["electricStrikeDelay"] = config.electricStrikeDelay;
    json["randomElectricStrikeDelay"] = config.randomElectricStrikeDelay;
    json["electricStrikeDuration"] = config.electricStrikeDuration;
    json["disableRtoAfterRing"] = config.disableRtoAfterRing;
    json["rtoTimeout"] = config.rtoTimeout;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::doorbellSuppressionToString(config.doorbellSuppression, str);
    json["doorbellSuppression"] = str;
    json["doorbellSuppressionDuration"] = config.doorbellSuppressionDuration;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::soundToString(config.soundRing, str);
    json["soundRing"] = str;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::soundToString(config.soundOpen, str);
    json["soundOpen"] = str;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::soundToString(config.soundRto, str);
    json["soundRto"] = str;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::soundToString(config.soundCm, str);
    json["soundCm"] = str;
    json["soundConfirmation"] = config.soundConfirmation;
    json["soundLevel"] = config.soundLevel;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::buttonPressActionToString(config.singleButtonPressAction, str);
    json["singleButtonPressAction"] = str;
    memset(str, 0, sizeof(str));
    NukiOpenerHelper::buttonPressActionToString(config.doubleButtonPressAction, str);
    json["doubleButtonPressAction"] = str;
    memset(str, 0, sizeof(str));
    _network->batteryTypeToString(config.batteryType, str);
    json["batteryType"] = str;
    json["automaticBatteryTypeDetection"] = config.automaticBatteryTypeDetection;
    json["rebootNuki"] = 0;
    json["recalibrateNuki"] = 0;

    serializeJson(json, _buffer, _bufferSize);
    _nukiPublisher->publishString(mqtt_topic_config_advanced_json, _buffer, true);

    if(!_disableNonJSON)
    {
        _nukiPublisher->publishUInt(mqtt_topic_config_sound_level, config.soundLevel, true);
    }
}

void NukiNetworkOpener::publishRssi(const int &rssi)
{
    _nukiPublisher->publishInt(mqtt_topic_lock_rssi, rssi, true);
}

void NukiNetworkOpener::publishRetry(const std::string& message)
{
    _nukiPublisher->publishString(mqtt_topic_lock_retry, message, true);
}

void NukiNetworkOpener::publishBleAddress(const std::string &address)
{
    _nukiPublisher->publishString(mqtt_topic_lock_address, address, true);
}

void NukiNetworkOpener::publishTimeControl(const std::list<NukiOpener::TimeControlEntry>& timeControlEntries, uint maxTimeControlEntryCount)
{
    bool topicPerEntry = _preferences->getBool(preference_timecontrol_topic_per_entry, false);
    uint index = 0;
    char str[50];
    char uidString[20];
    itoa(_preferences->getUInt(preference_nuki_id_opener, 0), uidString, 16);
    String baseTopic = _preferences->getString(preference_mqtt_lock_path);
    baseTopic.concat("/opener");
    PsramJsonAllocator allocator;
    JsonDocument json(&allocator);

    for(const auto& entry : timeControlEntries)
    {
        auto jsonEntry = json.add<JsonVariant>();
        NukiJson::timeControlEntry(entry, jsonEntry, NukiOpener::lockactionToString);

        if(topicPerEntry)
        {
            String basePath = mqtt_topic_timecontrol;
            basePath.concat("/entries/");
            basePath.concat(std::to_string(index).c_str());
            jsonEntry["index"] = index;
            serializeJson(jsonEntry, _buffer, _bufferSize);
            _nukiPublisher->publishString(basePath.c_str(), _buffer, true);
            String basePathPrefix = "~";
            basePathPrefix.concat(basePath);
            const char *basePathPrefixChr = basePathPrefix.c_str();
            std::string baseCommand = std::string("{ \"action\": \"update\", \"entryId\": \"") + std::to_string(entry.entryId);
            std::string enaCommand = baseCommand + (char*)"\", \"enabled\": \"1\" }";
            std::string disCommand = baseCommand + (char*)"\", \"enabled\": \"0\" }";
            std::string mqttDeviceName = std::string("timecontrol_") + std::to_string(index);
            std::string uidStringPostfix = std::string("_") + mqttDeviceName;
            std::string displayName = std::string("Timecontrol - ") + std::to_string(entry.entryId);

            _network->publishHassTopic("switch",
                                       mqttDeviceName.c_str(),
                                       uidString,
                                       uidStringPostfix.c_str(),
                                       displayName.c_str(),
                                       _nukiName,
                                       baseTopic.c_str(),
                                       String("~") + basePath.c_str(),
                                       (char*)"Opener",
                                       "",
                                       "",
                                       "diagnostic",
                                       String("~") + mqtt_topic_timecontrol_action,
            {
                { (char*)"json_attr_t", (char*)basePathPrefixChr },
                { (char*)"pl_on", (char*)enaCommand.c_str() },
                { (char*)"pl_off", (char*)disCommand.c_str() },
                { (char*)"val_tpl", (char*)"{{value_json.enabled}}" },
                { (char*)"stat_on", (char*)"1" },
                { (char*)"stat_off", (char*)"0" }
            });
        }

        ++index;
    }

    _nukiPublisher->publishJson(mqtt_topic_timecontrol_json, json, _buffer, _bufferSize, true);

    for(int j=timeControlEntries.size(); j<maxTimeControlEntryCount; j++)
    {
        String entriesTopic = _mqttPath;
        entriesTopic.concat(mqtt_topic_timecontrol_entries);
        entriesTopic.concat("/");
        _network->removeTopic(entriesTopic, (char*)std::to_string(j).c_str());
        std::string mqttDeviceName = std::string("timecontrol_") + std::to_string(j);
        _network->removeHassTopic((char*)"switch", (char*)mqttDeviceName.c_str(), uidString);
    }
}

void NukiNetworkOpener::publishConfigCommandResult(const char* result)
{
    recordCommandResult(result);
    _nukiPublisher->publishString(mqtt_topic_config_action_command_result, result, true);
}

void NukiNetworkOpener::publishKeypadCommandResult(const char* result)
{
    if(_disableNonJSON)
    {
        return;
    }
    _nukiPublisher->publishString(mqtt_topic_keypad_command_result, result, true);
}

void NukiNetworkOpener::publishKeypadJsonCommandResult(const char* result)
{
    recordCommandResult(result);
    publishKeypadRequestResult(result);
    _nukiPublisher->publishString(mqtt_topic_keypad_json_command_result, result, true);
}

void NukiNetworkOpener::publishTimeControlCommandResult(const char* result)
{
    recordCommandResult(result);
    _nukiPublisher->publishString(mqtt_topic_timecontrol_command_result, result, true);
}

void NukiNetworkOpener::recordCommandResult(const char* result)
{
    _lastCommandResult = result;
    ++_commandResultCounter;
}

const String& NukiNetworkOpener::lastCommandResult() const
{
    return _lastCommandResult;
}

uint32_t NukiNetworkOpener::commandResultCounter() const
{
    return _commandResultCounter;
}

void NukiNetworkOpener::publishAuthCommandResult(const char* result)
{
    recordCommandResult(result);
    _nukiPublisher->publishString(mqtt_topic_auth_command_result, result, true);
}

void NukiNetworkOpener::publishStatusUpdated(const bool statusUpdated)
{
    _nukiPublisher->publishBool(mqtt_topic_lock_status_updated, statusUpdated, true);
}

void NukiNetworkOpener::setLockActionReceivedCallback(LockActionResult (*lockActionReceivedCallback)(const char *))
{
    _lockActionReceivedCallback = lockActionReceivedCallback;
}

void NukiNetworkOpener::setConfigUpdateReceivedCallback(void (*configUpdateReceivedCallback)(const char *))
{
    _configUpdateReceivedCallback = configUpdateReceivedCallback;
}

void NukiNetworkOpener::setKeypadCommandReceivedCallback(void (*keypadCommandReceivedReceivedCallback)(const char* command, const uint& id, const String& name, const String& code, const int& enabled))
{
    if(_disableNonJSON)
    {
        return;
    }
    _keypadCommandReceivedReceivedCallback = keypadCommandReceivedReceivedCallback;
}

void NukiNetworkOpener::setKeypadJsonCommandReceivedCallback(void (*keypadJsonCommandReceivedReceivedCallback)(const char *))
{
    _keypadJsonCommandReceivedReceivedCallback = keypadJsonCommandReceivedReceivedCallback;
}

void NukiNetworkOpener::setTimeControlCommandReceivedCallback(void (*timeControlCommandReceivedReceivedCallback)(const char *))
{
    _timeControlCommandReceivedReceivedCallback = timeControlCommandReceivedReceivedCallback;
}

void NukiNetworkOpener::setAuthCommandReceivedCallback(void (*authCommandReceivedReceivedCallback)(const char *))
{
    _authCommandReceivedReceivedCallback = authCommandReceivedReceivedCallback;
}

void NukiNetworkOpener::buildMqttPath(const char* path, char* outPath)
{
    strcpy(outPath, _mqttPath);
    strcat(outPath, path);
}

void NukiNetworkOpener::subscribe(const char *path)
{
    char prefixedPath[500];
    buildMqttPath(path, prefixedPath);
    _network->subscribe(prefixedPath, MQTT_QOS_LEVEL);
}

bool NukiNetworkOpener::comparePrefixedPath(const char *fullPath, const char *subPath)
{
    const size_t prefixLength = strlen(_mqttPath);
    return strncmp(fullPath, _mqttPath, prefixLength) == 0 && strcmp(fullPath + prefixLength, subPath) == 0;
}

int NukiNetworkOpener::mqttConnectionState()
{
    return _network->mqttConnectionState();
}

int NukiNetworkOpener::takeConnectionHold()
{
    return _connectionHoldSeconds.exchange(0);
}

uint8_t NukiNetworkOpener::queryCommands()
{
    uint8_t qc = _queryCommands;
    _queryCommands = 0;
    return qc;
}

bool NukiNetworkOpener::hassRefreshRequested()
{
    return _network->takeHassRefresh(2);
}

void NukiNetworkOpener::setupHASS(int type, uint32_t nukiId, char* nukiName, const char* firmwareVersion, const char* hardwareVersion, bool hasDoorSensor, bool hasKeypad)
{
    _network->setupHASS(type, nukiId, nukiName, firmwareVersion, hardwareVersion, hasDoorSensor, hasKeypad);
}