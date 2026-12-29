#pragma once

#include <list>
#include "NukiDataTypes.h"
#include "PreferencesKeys.h"
#include "Logger.h"
#include "EspMillis.h"
#include "Config.h"

template<typename TDerived, typename TTraits>
class NukiEntryReader
{
public:
    void updateKeypadInfo();
    void updateKeypadConfig();
    void updateFingerprints(bool retrieved);
    void updateLogEnabled();
    void updateAuthData(bool retrieved);
    void updateKeypad(bool retrieved);
    void updateTimeControl(bool retrieved);
    void updateAuth(bool retrieved);
};

template<typename TDerived, typename TTraits>
void NukiEntryReader<TDerived, TTraits>::updateKeypadInfo()
{
    TDerived& d = static_cast<TDerived&>(*this);
    // One attempt, no retries: a device without a Keypad 2 refuses this every time.
    Nuki::AccessoryInfo info;
    Nuki::CmdResult result = d.nukiDevice().requestAccessoryInfo((uint8_t)Nuki::AccessoryType::Keypad2, &info);
    Log->printf("Querying %s keypad info: ", TTraits::deviceNameLower());
    TTraits::printCommandResult(result);

    if(result == Nuki::CmdResult::Success)
    {
        d._network->publishKeypadInfo(info);
    }
    d.postponeBleWatchdog();
}

template<typename TDerived, typename TTraits>
void NukiEntryReader<TDerived, TTraits>::updateKeypadConfig()
{
    TDerived& d = static_cast<TDerived&>(*this);
    Nuki::Keypad2Config config;
    Nuki::CmdResult result = d.nukiDevice().requestKeypad2Config(&config);
    Log->printf("Querying %s keypad settings: ", TTraits::deviceNameLower());
    TTraits::printCommandResult(result);

    if(result == Nuki::CmdResult::Success)
    {
        d._network->publishKeypadConfig(config);
    }
    d.postponeBleWatchdog();
}

template<typename TDerived, typename TTraits>
void NukiEntryReader<TDerived, TTraits>::updateFingerprints(bool retrieved)
{
    TDerived& d = static_cast<TDerived&>(*this);
    if(!retrieved)
    {
        // The entries arrive after the command; read the list a moment later.
        Nuki::CmdResult result = d.nukiDevice().retrieveFingerprintEntries();
        Log->printf("Querying %s fingerprints: ", TTraits::deviceNameLower());
        TTraits::printCommandResult(result);
        if(result == Nuki::CmdResult::Success)
        {
            d._waitFingerprintUpdateTs = espMillis() + 5000;
        }
        d.postponeBleWatchdog();
        return;
    }

    std::list<Nuki::FingerprintEntry> entries;
    d.nukiDevice().getFingerprintEntries(&entries);
    Log->printf("%s fingerprints: ", TTraits::deviceName());
    Log->println(entries.size());
    d._network->publishFingerprints(entries);
}

template<typename TDerived, typename TTraits>
void NukiEntryReader<TDerived, TTraits>::updateLogEnabled()
{
    TDerived& d = static_cast<TDerived&>(*this);
    if(!d.isPinValid())
    {
        return;
    }
    bool enabled = false;
    Nuki::CmdResult result = d.nukiDevice().requestLoggingEnabled(&enabled);
    Log->printf("Querying %s activity log state: ", TTraits::deviceNameLower());
    TTraits::printCommandResult(result);

    if(result == Nuki::CmdResult::Success)
    {
        d._network->publishLogEnabled(enabled);
    }
    d.postponeBleWatchdog();
}

template<typename TDerived, typename TTraits>
void NukiEntryReader<TDerived, TTraits>::updateAuthData(bool retrieved)
{
    TDerived& d = static_cast<TDerived&>(*this);
    if(!d.isPinValid())
    {
        Log->printf("No valid Nuki %s PIN set\n", TTraits::deviceName());
        return;
    }

    if(!retrieved)
    {
        Nuki::CmdResult result = (Nuki::CmdResult)-1;

        result = d._nukiRetryHandler->retryComm([&]()
        {
            return d.nukiDevice().retrieveLogEntries(0, d._preferences->getInt(preference_authlog_max_entries, MAX_AUTHLOG), 1, false);
        });

        Log->print("Retrieving log entries: ");
        TTraits::printCommandResult(result);
        if(result == Nuki::CmdResult::Success)
        {
            d._waitAuthLogUpdateTs = espMillis() + 5000;
            d.waitForLogEntries(d._preferences->getInt(preference_authlog_max_entries, MAX_AUTHLOG));

            std::list<typename TTraits::LogEntry> log;
            d.nukiDevice().getLogEntries(&log);

            if(log.size() > d._preferences->getInt(preference_authlog_max_entries, 3))
            {
                log.resize(d._preferences->getInt(preference_authlog_max_entries, 3));
            }

            log.sort([](const typename TTraits::LogEntry& a, const typename TTraits::LogEntry& b)
            {
                return a.index < b.index;
            });

            if(log.size() > 0)
            {
                if(d.retrieveMissingLogEntries(log))
                {
                    d._waitAuthLogUpdateTs = 0;
                    d._network->publishAuthorizationInfo(log, false);
                }
                d._network->publishAuthorizationInfo(log, true);
            }
        }
    }
    else
    {
        std::list<typename TTraits::LogEntry> log;
        d.nukiDevice().getLogEntries(&log);

        if(log.size() > d._preferences->getInt(preference_authlog_max_entries, MAX_AUTHLOG))
        {
            log.resize(d._preferences->getInt(preference_authlog_max_entries, MAX_AUTHLOG));
        }

        log.sort([](const typename TTraits::LogEntry& a, const typename TTraits::LogEntry& b)
        {
            return a.index < b.index;
        });

        Log->print("Log size: ");
        Log->println(log.size());

        if(log.size() > 0)
        {
            d._network->publishAuthorizationInfo(log, false);
        }
    }

    d.postponeBleWatchdog();
}

template<typename TDerived, typename TTraits>
void NukiEntryReader<TDerived, TTraits>::updateKeypad(bool retrieved)
{
    TDerived& d = static_cast<TDerived&>(*this);
    if(!d._preferences->getBool(preference_keypad_info_enabled))
    {
        return;
    }

    if(!d.isPinValid())
    {
        Log->printf("No valid Nuki %s PIN set\n", TTraits::deviceName());
        return;
    }

    if(!retrieved)
    {
        Nuki::CmdResult result = (Nuki::CmdResult)-1;

        result = d._nukiRetryHandler->retryComm([&]()
        {
            return d.nukiDevice().retrieveKeypadEntries(0, d._preferences->getInt(preference_keypad_max_entries, MAX_KEYPAD));
        });
        Log->printf("Querying %s keypad: ", TTraits::deviceNameLower());
        TTraits::printCommandResult(result);

        if(result == Nuki::CmdResult::Success && d._waitKeypadUpdateTs == 0)
        {
            d._waitKeypadUpdateTs = espMillis() + 5000;
        }
    }
    else
    {
        std::list<typename TTraits::KeypadEntry> entries;
        d.nukiDevice().getKeypadEntries(&entries);
        size_t receivedCount = entries.size();
        entries.remove_if([](const typename TTraits::KeypadEntry& entry)
        {
            return entry.codeId == 0xFFFF;
        });
        if(entries.size() != receivedCount && d._keypadBlankReads < 3)
        {
            d._keypadBlankReads++;
            d._nextKeypadUpdateTs = espMillis() + 3000;
            Log->printf("%s keypad list holds a blank record, reading it again\n", TTraits::deviceName());
            d.postponeBleWatchdog();
            return;
        }
        d._keypadBlankReads = 0;
        {
            int64_t nowTs = espMillis();
            auto it = d._keypadDeleted.begin();
            while(it != d._keypadDeleted.end())
            {
                if(nowTs - it->second > 300000)
                {
                    it = d._keypadDeleted.erase(it);
                }
                else
                {
                    ++it;
                }
            }
            auto e = entries.begin();
            while(e != entries.end())
            {
                bool deleted = false;
                for(const auto& del : d._keypadDeleted)
                {
                    if(del.first == e->codeId)
                    {
                        deleted = true;
                        break;
                    }
                }
                if(deleted)
                {
                    e = entries.erase(e);
                }
                else
                {
                    ++e;
                }
            }
        }

        Log->printf("%s keypad codes: ", TTraits::deviceName());
        Log->println(entries.size());

        entries.sort([](const typename TTraits::KeypadEntry& a, const typename TTraits::KeypadEntry& b)
        {
            return a.codeId < b.codeId;
        });

        if(entries.size() > d._preferences->getInt(preference_keypad_max_entries, MAX_KEYPAD))
        {
            entries.resize(d._preferences->getInt(preference_keypad_max_entries, MAX_KEYPAD));
        }

        uint keypadCount = entries.size();
        if(keypadCount > d._maxKeypadCodeCount)
        {
            d._maxKeypadCodeCount = keypadCount;
            d._preferences->putUInt(TTraits::maxKeypadCodeCountKey(), d._maxKeypadCodeCount);
        }

        d._network->publishKeypad(entries, d._maxKeypadCodeCount);
        d._keypadEntriesCache = entries;

        d._keypadCodeIds.clear();
        d._keypadCodes.clear();
        d._keypadCodeIds.reserve(entries.size());
        d._keypadCodes.reserve(entries.size());
        for(const auto& entry : entries)
        {
            d._keypadCodeIds.push_back(entry.codeId);
            d._keypadCodes.push_back(entry.code);
        }
    }

    d.postponeBleWatchdog();
}

template<typename TDerived, typename TTraits>
void NukiEntryReader<TDerived, TTraits>::updateTimeControl(bool retrieved)
{
    TDerived& d = static_cast<TDerived&>(*this);
    if(!d._preferences->getBool(preference_timecontrol_info_enabled))
    {
        return;
    }

    if(!d.isPinValid())
    {
        Log->printf("No valid Nuki %s PIN set\n", TTraits::deviceName());
        return;
    }

    if(!retrieved)
    {
        Nuki::CmdResult result = (Nuki::CmdResult)-1;

        result = d._nukiRetryHandler->retryComm([&]()
        {
            return d.nukiDevice().retrieveTimeControlEntries();
        });
        Log->printf("Querying %s timecontrol: ", TTraits::deviceNameLower());
        TTraits::printCommandResult(result);

        if(result == Nuki::CmdResult::Success)
        {
            d._waitTimeControlUpdateTs = espMillis() + 5000;
        }
    }
    else
    {
        std::list<typename TTraits::TimeControlEntry> timeControlEntries;
        d.nukiDevice().getTimeControlEntries(&timeControlEntries);

        Log->printf("%s timecontrol entries: ", TTraits::deviceName());
        Log->println(timeControlEntries.size());

        timeControlEntries.sort([](const typename TTraits::TimeControlEntry& a, const typename TTraits::TimeControlEntry& b)
        {
            return a.entryId < b.entryId;
        });

        if(timeControlEntries.size() > d._preferences->getInt(preference_timecontrol_max_entries, MAX_TIMECONTROL))
        {
            timeControlEntries.resize(d._preferences->getInt(preference_timecontrol_max_entries, MAX_TIMECONTROL));
        }

        uint timeControlCount = timeControlEntries.size();
        if(timeControlCount > d._maxTimeControlEntryCount)
        {
            d._maxTimeControlEntryCount = timeControlCount;
            d._preferences->putUInt(TTraits::maxTimeControlEntryCountKey(), d._maxTimeControlEntryCount);
        }

        d._network->publishTimeControl(timeControlEntries, d._maxTimeControlEntryCount);
        d._timeControlEntriesCache = timeControlEntries;

        d._timeControlIds.clear();
        d._timeControlIds.reserve(timeControlEntries.size());
        for(const auto& entry : timeControlEntries)
        {
            d._timeControlIds.push_back(entry.entryId);
        }
    }

    d.postponeBleWatchdog();
}

template<typename TDerived, typename TTraits>
void NukiEntryReader<TDerived, TTraits>::updateAuth(bool retrieved)
{
    TDerived& d = static_cast<TDerived&>(*this);
    if(!d.isPinValid())
    {
        Log->printf("No valid Nuki %s PIN set\n", TTraits::deviceName());
        return;
    }

    if(!d._preferences->getBool(preference_auth_info_enabled))
    {
        return;
    }

    if(!retrieved)
    {
        Nuki::CmdResult result = (Nuki::CmdResult)-1;

        result = d._nukiRetryHandler->retryComm([&]()
        {
            return d.nukiDevice().retrieveAuthorizationEntries(0, d._preferences->getInt(preference_auth_max_entries, MAX_AUTH));
        });
        Log->printf("Querying %s authorization: ", TTraits::deviceNameLower());
        TTraits::printCommandResult(result);

        TTraits::printCommandResult(result);
        if(result == Nuki::CmdResult::Success)
        {
            d._waitAuthUpdateTs = espMillis() + 5000;
        }
    }
    else
    {
        std::list<typename TTraits::AuthorizationEntry> authEntries;
        d.nukiDevice().getAuthorizationEntries(&authEntries);

        memset(d._authCountByType, 0, sizeof(d._authCountByType));
        for(const auto& entry : authEntries)
        {
            ++d._authCountByType[entry.idType < 6 ? entry.idType : 6];
        }
        d._authEntriesRead = true;

        Log->printf("%s authorization entries: ", TTraits::deviceName());
        Log->println(authEntries.size());

        authEntries.sort([](const typename TTraits::AuthorizationEntry& a, const typename TTraits::AuthorizationEntry& b)
        {
            return a.authId < b.authId;
        });

        if(authEntries.size() > d._preferences->getInt(preference_auth_max_entries, MAX_AUTH))
        {
            authEntries.resize(d._preferences->getInt(preference_auth_max_entries, MAX_AUTH));
        }

        uint authCount = authEntries.size();
        if(authCount > d._maxAuthEntryCount)
        {
            d._maxAuthEntryCount = authCount;
            d._preferences->putUInt(TTraits::maxAuthEntryCountKey(), d._maxAuthEntryCount);
        }

        d._network->publishAuth(authEntries, d._maxAuthEntryCount);
        d._authEntriesCache = authEntries;

        d._authIds.clear();
        d._authIds.reserve(authEntries.size());
        for(const auto& entry : authEntries)
        {
            d._authIds.push_back(entry.authId);
        }
    }

    d.postponeBleWatchdog();
}
