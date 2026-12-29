#pragma once

#include <Preferences.h>
#include "ArduinoJson.h"
#include <PsychicHttp.h>
#include <vector>
#include "util/DuoAuth.h"

class ImportExport
{
public:
    explicit ImportExport(Preferences* preferences);
    void exportHttpsJson(JsonDocument &json);
    void exportMqttsJson(JsonDocument &json);
    void exportNukiHubJson(JsonDocument &json, bool redacted = false, bool pairing = false, bool nuki = false, bool nukiOpener = false);
    JsonDocument importJson(JsonDocument &doc);
    int checkDuoAuth(PsychicRequest *request);
    int checkDuoApprove();
    bool startDuoAuth(char* pushType = (char*)"");
    bool getTOTPEnabled();
    bool getBypassEnabled();
    bool checkTOTP(String* totpKey);
    bool checkBypass(String bypass);
    bool getDuoEnabled();
    bool getBypassGPIOEnabled();
    int getBypassGPIOHigh();
    int getBypassGPIOLow();
    void readSettings();
    void setAvailablePins(const std::vector<uint8_t>* availablePins);
    void setDuoCheckIP(String duoCheckIP);
    void setDuoCheckId(String duoCheckId);
    JsonDocument _duoSessions;
    JsonDocument _totpSessions;
    JsonDocument _sessionsOpts;
    JsonDocument _bypassSessions;
    int64_t _lastCodeCheck = 0;
    int64_t _lastCodeCheck2 = 0;
    int _invalidCount = 0;
    int _invalidCount2 = 0;
private:
    void saveSessions();
    Preferences* _preferences;
    const std::vector<uint8_t>* _availablePins = nullptr;
    bool _totpEnabled = false;
    bool _bypassEnabled = false;
    bool _duoActiveRequest;
    bool _duoEnabled = false;
    bool _bypassGPIO = false;
    bool _updateTime = false;
    int _bypassGPIOHigh = -1;
    int _bypassGPIOLow = -1;
    int64_t _duoRequestTS = 0;
    uint8_t _duoStatusErrors = 0;
    DuoAuth::Status duoPushStatus();
    String _duoTransactionId;
    String _duoHost;
    String _duoSkey;
    String _duoIkey;
    String _duoUser;
    String _duoCheckId;
    String _duoCheckIP;
    String _totpKey;
    String _bypassKey;
};

