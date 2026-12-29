#pragma once

#include <ArduinoJson.h>
#include "util/NukiHelper.h"
#include "util/StringUtil.h"

namespace NukiJson
{
inline void dateTime(char* out, int year, int month, int day, int hour, int minute, int second)
{
    snprintf(out, 20, "%04d-%02d-%02d %02d:%02d:%02d", year, month, day, hour, minute, second);
}

inline void timeOfDay(char* out, int hour, int minute)
{
    snprintf(out, 6, "%02d:%02d", hour, minute);
}

// "YYYY-MM-DD hh:mm:ss" of an activity log entry.
template<typename TLog>
void logTime(char* out, const TLog& log)
{
    dateTime(out, log.timeStampYear, log.timeStampMonth, log.timeStampDay, log.timeStampHour, log.timeStampMinute, log.timeStampSecond);
}

template<size_t N>
void setName(JsonVariant json, const char* key, const unsigned char (&name)[N])
{
    char text[N + 1];
    memcpy(text, name, N);
    text[N] = '\0';
    replaceInvalidUtf8(text);
    json[key] = text;
}

template<typename TEntry>
void keypadEntry(const TEntry& entry, JsonVariant json, bool includeCode)
{
    char dt[20];
    char tod[6];

    json["codeId"] = entry.codeId;
    if(includeCode)
    {
        json["code"] = entry.code;
    }
    json["enabled"] = entry.enabled;
    setName(json, "name", entry.name);
    dateTime(dt, entry.dateCreatedYear, entry.dateCreatedMonth, entry.dateCreatedDay, entry.dateCreatedHour, entry.dateCreatedMin, entry.dateCreatedSec);
    json["dateCreated"] = dt;
    json["lockCount"] = entry.lockCount;
    dateTime(dt, entry.dateLastActiveYear, entry.dateLastActiveMonth, entry.dateLastActiveDay, entry.dateLastActiveHour, entry.dateLastActiveMin, entry.dateLastActiveSec);
    json["dateLastActive"] = dt;
    json["timeLimited"] = entry.timeLimited;
    dateTime(dt, entry.allowedFromYear, entry.allowedFromMonth, entry.allowedFromDay, entry.allowedFromHour, entry.allowedFromMin, entry.allowedFromSec);
    json["allowedFrom"] = dt;
    dateTime(dt, entry.allowedUntilYear, entry.allowedUntilMonth, entry.allowedUntilDay, entry.allowedUntilHour, entry.allowedUntilMin, entry.allowedUntilSec);
    json["allowedUntil"] = dt;
    JsonArray weekdays = json["allowedWeekdays"].to<JsonArray>();
    NukiHelper::weekdaysToJsonArray(entry.allowedWeekdays, weekdays);
    timeOfDay(tod, entry.allowedFromTimeHour, entry.allowedFromTimeMin);
    json["allowedFromTime"] = tod;
    timeOfDay(tod, entry.allowedUntilTimeHour, entry.allowedUntilTimeMin);
    json["allowedUntilTime"] = tod;
}

// What the lock or opener last heard from its Keypad 2. The voltage arrives in millivolts.
template<typename TInfo>
void accessoryInfo(const TInfo& info, JsonVariant json)
{
    char dt[20];
    char version[16];

    json["nukiId"] = info.accessoryNukiId;
    json["type"] = info.accessoryType;
    snprintf(version, sizeof(version), "%d.%d.%d", info.firmwareVersion[0], info.firmwareVersion[1], info.firmwareVersion[2]);
    json["firmwareVersion"] = version;
    snprintf(version, sizeof(version), "%d.%d", info.hardwareRevision[0], info.hardwareRevision[1]);
    json["hardwareRevision"] = version;
    json["batteryVoltage"] = (float)info.mostRecentBatteryVoltage / 1000.0;
    json["temperature"] = (int8_t)info.mostRecentTemperature;
    dateTime(dt, info.dateYear, info.dateMonth, info.dateDay, info.dateHour, info.dateMinute, info.dateSecond);
    json["lastUpdate"] = dt;
}

// The lock's lifetime counters. Voltages arrive in millivolts.
template<typename TStats>
void generalStatistics(const TStats& stats, JsonVariant json)
{
    char dt[20];

    json["version"] = stats.version;
    snprintf(dt, sizeof(dt), "%04d-%02d-%02d", stats.firstCalibrationYear, stats.firstCalibrationMonth, stats.firstCalibrationDay);
    json["firstCalibration"] = dt;
    json["calibrationCount"] = stats.calibrationCount;
    json["lockActionCount"] = stats.lockActionCount;
    json["unlatchCount"] = stats.unlatchCount;
    dateTime(dt, stats.lastRebootDateYear, stats.lastRebootDateMonth, stats.lastRebootDateDay, stats.lastRebootDateHour, stats.lastRebootDateMinute, stats.lastRebootDateSecond);
    json["lastReboot"] = dt;
    dateTime(dt, stats.lastChargeDateYear, stats.lastChargeDateMonth, stats.lastChargeDateDay, stats.lastChargeDateHour, stats.lastChargeDateMinute, stats.lastChargeDateSecond);
    json["lastCharge"] = dt;
    json["initialBatteryVoltage"] = (float)stats.initialBatteryVoltage / 1000.0;
    json["actionsDuringBatteryCycle"] = stats.numActionsDuringBatteryCycle;
    json["unexpectedReboots"] = stats.numUnexpectedReboots;
}

// One day of the lock's statistics. Voltages arrive in millivolts, currents in milliamperes.
template<typename TStats>
void dailyStatistics(const TStats& stats, JsonVariant json)
{
    char date[11];

    snprintf(date, sizeof(date), "%04d-%02d-%02d", stats.dateYear, stats.dateMonth, stats.dateDay);
    json["date"] = date;
    json["successfulLockActions"] = stats.countSuccessfulLockActions;
    json["erroneousLockActions"] = stats.countErroneousLockActions;
    json["avgCurrentLock"] = stats.avgCurrentConsumptionLock;
    json["maxCurrentLock"] = stats.maxCurrentConsumptionLock;
    json["batteryMinStartVoltageLock"] = (float)stats.batteryMinStartVoltageLock / 1000.0;
    json["successfulUnlatchActions"] = stats.countSuccessfulUnlatchActions;
    json["erroneousUnlatchActions"] = stats.countErroneousUnlatchActions;
    json["avgCurrentUnlatch"] = stats.avgCurrentConsumptionUnlatch;
    json["maxCurrentUnlatch"] = stats.maxCurrentConsumptionUnlatch;
    json["batteryMinStartVoltageUnlatch"] = (float)stats.batteryMinStartVoltageUnlatch / 1000.0;
    json["incomingCommands"] = stats.incomingCommands;
    json["outgoingCommands"] = stats.outgoingCommands;
    json["maxTemperature"] = (int8_t)stats.maxTemperature;
    json["minTemperature"] = (int8_t)stats.minTemperature;
    json["avgTemperature"] = (int8_t)stats.avgTemperature;
    json["doorSensorStatusChanges"] = stats.numDoorSensorStatusChanges;
    json["maxBatteryPercentage"] = stats.maxBatteryPercentage;
    json["minBatteryPercentage"] = stats.minBatteryPercentage;
    json["idleTime"] = stats.idleTime;
    json["connectionTime"] = stats.connectionTime;
    json["actionTime"] = stats.actionTime;
}

// A fingerprint stored on a Keypad 2. Its id is 32 bytes, written as 64 hex digits.
template<typename TEntry>
void fingerprintEntry(const TEntry& entry, JsonVariant json)
{
    char id[65];
    for(int i = 0; i < 32; i++)
    {
        snprintf(&id[i * 2], 3, "%02x", entry.fingerprintId[i]);
    }
    json["fingerprintId"] = id;
    json["keypadCodeId"] = entry.keypadCodeId;
    setName(json, "name", entry.name);
}

// Reads 64 hex digits into 32 bytes. False when the text is anything else.
inline bool fingerprintIdFromHex(const char* hex, uint8_t out[32])
{
    if(hex == nullptr || strlen(hex) != 64)
    {
        return false;
    }
    for(int i = 0; i < 32; i++)
    {
        char pair[3] = {hex[i * 2], hex[i * 2 + 1], 0};
        char* end = nullptr;
        out[i] = (uint8_t)strtoul(pair, &end, 16);
        if(end != pair + 2)
        {
            return false;
        }
    }
    return true;
}

// The settings of a Keypad 2. The three NFC and theft fields are only there on firmware that sends them (255 = not sent).
template<typename TConfig>
void keypad2Config(const TConfig& config, JsonVariant json)
{
    json["updatePending"] = config.updatePending;
    json["ledBrightness"] = config.ledBrightness;
    json["batteryType"] = config.batteryType;
    json["buttonMode"] = config.buttonMode;
    json["lockAction"] = config.lockAction;
    if(config.nfcMode != 255)
    {
        json["nfcMode"] = config.nfcMode;
        json["nfcPollingInterval"] = config.nfcPollingInterval;
    }
    if(config.theftDetection != 255)
    {
        json["theftDetection"] = config.theftDetection;
    }
}

template<typename TEntry, typename TLockActionToString>
void timeControlEntry(const TEntry& entry, JsonVariant json, TLockActionToString lockActionToString)
{
    char tod[6];
    char action[50] = {0};

    json["entryId"] = entry.entryId;
    json["enabled"] = entry.enabled;
    JsonArray weekdays = json["weekdays"].to<JsonArray>();
    NukiHelper::weekdaysToJsonArray(entry.weekdays, weekdays);
    timeOfDay(tod, entry.timeHour, entry.timeMin);
    json["time"] = tod;
    lockActionToString(entry.lockAction, action);
    json["lockAction"] = action;
}

template<typename TEntry>
void authEntry(const TEntry& entry, JsonVariant json)
{
    char dt[20];
    char tod[6];

    json["authId"] = entry.authId;
    json["idType"] = entry.idType;
    json["enabled"] = entry.enabled;
    setName(json, "name", entry.name);
    json["remoteAllowed"] = entry.remoteAllowed;
    dateTime(dt, entry.createdYear, entry.createdMonth, entry.createdDay, entry.createdHour, entry.createdMinute, entry.createdSecond);
    json["dateCreated"] = dt;
    json["lockCount"] = entry.lockCount;
    dateTime(dt, entry.lastActYear, entry.lastActMonth, entry.lastActDay, entry.lastActHour, entry.lastActMinute, entry.lastActSecond);
    json["dateLastActive"] = dt;
    json["timeLimited"] = entry.timeLimited;
    dateTime(dt, entry.allowedFromYear, entry.allowedFromMonth, entry.allowedFromDay, entry.allowedFromHour, entry.allowedFromMinute, entry.allowedFromSecond);
    json["allowedFrom"] = dt;
    dateTime(dt, entry.allowedUntilYear, entry.allowedUntilMonth, entry.allowedUntilDay, entry.allowedUntilHour, entry.allowedUntilMinute, entry.allowedUntilSecond);
    json["allowedUntil"] = dt;
    JsonArray weekdays = json["allowedWeekdays"].to<JsonArray>();
    NukiHelper::weekdaysToJsonArray(entry.allowedWeekdays, weekdays);
    timeOfDay(tod, entry.allowedFromTimeHour, entry.allowedFromTimeMin);
    json["allowedFromTime"] = tod;
    timeOfDay(tod, entry.allowedUntilTimeHour, entry.allowedUntilTimeMin);
    json["allowedUntilTime"] = tod;
}
}
