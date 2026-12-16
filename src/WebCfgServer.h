#pragma once

#include <Preferences.h>
#include "util/OtaImage.h"
#include <PsychicHttp.h>
#include <atomic>
#include "enums/NukiPinState.h"
#include "WebSessionProvider.h"
#include "WebCfgSettings.h"

#ifdef CONFIG_ESP_HTTPS_SERVER_ENABLE
#include <PsychicHttpsServer.h>
#endif
#include "esp_ota_ops.h"
#include "Config.h"

#ifndef NUKI_HUB_UPDATER
#include "NukiWrapper.h"
#include "NukiNetworkLock.h"
#include "NukiOpenerWrapper.h"
#include "Gpio.h"
#include "ImportExport.h"

extern TaskHandle_t nukiTaskHandle;
extern bool nuki_hub_https_server_enabled;

enum class TokenType
{
    None,
    MqttServer,
    MqttPort,
    MqttUser,
    MqttPass,
    MqttPath,
    QueryIntervalLockstate,
    QueryIntervalBattery,
};

#else
#include "NukiNetwork.h"
#include "ImportExport.h"
#endif

extern TaskHandle_t networkTaskHandle;

class WebCfgServer
{
public:
#ifndef NUKI_HUB_UPDATER
    WebCfgServer(NukiWrapper* nuki, NukiOpenerWrapper* nukiOpener, NukiNetwork* network, Gpio* gpio, Preferences* preferences, bool allowRestartToPortal, uint8_t partitionType, PsychicHttpServer* psychicServer, ImportExport* importExport);
    void updateWebSerial();
private:
    static void drainWebSerialWork(void* arg);
    void drainWebSerialQueue();
    std::atomic<bool> _webSerialDrainQueued{false};
public:
#else
    WebCfgServer(NukiNetwork* network, Preferences* preferences, bool allowRestartToPortal, uint8_t partitionType, PsychicHttpServer* psychicServer, ImportExport* importExport);
#endif
    ~WebCfgServer() = default;

    void initialize();
    void expirePendingApprovalRequest();

private:
    #ifndef NUKI_HUB_UPDATER
    bool processImport(PsychicRequest *request, PsychicResponse* resp, String& message);
    esp_err_t sendSettings(PsychicRequest *request, PsychicResponse* resp, bool adminKey = false);
    bool processArgs(PsychicRequest *request, PsychicResponse* resp, String& message);
    struct ProcessArgsState
    {
        bool configChanged = false;
        bool clearSession = false;
        bool newMFA = false;
        bool restartServicesNoReconnect = false;
        bool restartServicesReconnect = false;
    };
    void applySettings(PsychicRequest *request, const Setting* settings, size_t count, ProcessArgsState& state);
    void printSetting(PsychicStreamResponse* response, const Setting* settings, size_t count, const char* token);
    void processMqttArgs(PsychicRequest *request, ProcessArgsState& state, String& message);
    void processNetworkArgs(PsychicRequest *request, ProcessArgsState& state, String& message);
    void processCredentialsArgs(PsychicRequest *request, ProcessArgsState& state, String& message);
    void processNukiArgs(PsychicRequest *request, ProcessArgsState& state, String& message);
    void processAdvancedArgs(PsychicRequest *request, ProcessArgsState& state, String& message);
    void processGpioArgs(PsychicRequest *request, PsychicResponse* resp);
    void processStatusLedArgs(PsychicRequest *request);
    esp_err_t buildHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildAccLvlHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildCredHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildImportExportHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildNetworkConfigHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildMqttConfigHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildMqttSSLConfigHtml(PsychicRequest *request, PsychicResponse* resp, int type=0);
    esp_err_t buildHttpSSLConfigHtml(PsychicRequest *request, PsychicResponse* resp, int type=0);
    esp_err_t buildStatusHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildAdvancedConfigHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildNukiConfigHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildDevicesHtml(PsychicRequest *request, PsychicResponse* resp);
    void printDeviceSelection(PsychicStreamResponse* response);
    void printAccessory(PsychicStreamResponse* response, const char* token, const char* description, bool forced, bool paired, bool detected);
    esp_err_t buildGpioConfigHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildStatusLedConfigHtml(PsychicRequest *request, PsychicResponse* resp);
#ifndef CONFIG_IDF_TARGET_ESP32H2
    esp_err_t buildConfigureWifiHtml(PsychicRequest *request, PsychicResponse* resp);
#endif
    esp_err_t buildInfoHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildCustomNetworkConfigHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t processUnpair(PsychicRequest *request, PsychicResponse* resp, bool opener);
    esp_err_t processUpdate(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t processFactoryReset(PsychicRequest *request, PsychicResponse* resp);
    void printTextarea(PsychicStreamResponse *response, const char *token, const char *description, const char *value, const size_t& maxLength, const bool& enabled = true, const bool& showLengthRestriction = false);
    void printDropDown(PsychicStreamResponse *response, const char *token, const char *description, const String preselectedValue, std::vector<std::pair<String, String>> options, const String className);
    void printSetupStep(PsychicStreamResponse *response, const char *title, const char *targetPath, bool done, int index);
    void buildNavigationMenuEntry(PsychicStreamResponse *response, const char *title, const char *targetPath, const char* warningMessage = "");

    const std::vector<std::pair<String, String>> getNetworkDetectionOptions() const;
    const std::vector<std::pair<String, String>> getGpioOptions() const;
    const std::vector<std::pair<String, String>> getNetworkCustomPHYOptions() const;
#if defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32P4)
    const std::vector<std::pair<String, String>> getNetworkCustomCLKOptions() const;
#endif
#ifdef NUKI_HUB_HTTPS_SERVER
    void createSSLCertificate();
#endif
    const String getPreselectionForGpio(const uint8_t& pin) const;
    const String pinStateToString(const NukiPinState& value) const;

    void printParameter(PsychicStreamResponse *response, const char* description, const char* value, const char *link = "", const char *id = "");
    bool isParameterTrue(PsychicRequest *request, const char* key);

    NukiWrapper* _nuki = nullptr;
    NukiOpenerWrapper* _nukiOpener = nullptr;
    Gpio* _gpio = nullptr;
    bool _brokerConfigured = false;
    int _restartServicesRequired = 0;
#endif

    bool _rebootRequired = false;
    std::vector<String> _ssidList;
    std::vector<int> _rssiList;
    String generateConfirmCode();
    void storePendingApprovalRequest(PsychicRequest *request);
    void restorePendingApprovalRequest(PsychicRequest *request, String& page);
    void clearPendingApprovalRequest();
    String _confirmCode = "----";

    esp_err_t logoutSession(PsychicRequest *request, PsychicResponse* resp);

    bool isAuthenticated(PsychicRequest *request, int type = 0);
    bool processLogin(PsychicRequest *request, PsychicResponse* resp);
    bool processTOTP(PsychicRequest *request, PsychicResponse* resp);
    bool processBypass(PsychicRequest *request, PsychicResponse* resp);
    int doAuthentication(PsychicRequest *request);
    bool useTOTP(PsychicRequest *request);
    esp_err_t buildCoredumpHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildLoginHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildBypassHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildTOTPHtml(PsychicRequest *request, PsychicResponse* resp, int type);
    esp_err_t buildDuoHtml(PsychicRequest *request, PsychicResponse* resp, int type);
    esp_err_t buildDuoCheckHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildSSIDListHtml(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t buildConfirmHtml(PsychicRequest *request, PsychicResponse* resp, const String &message, uint32_t redirectDelay = 5, bool redirect = false, String redirectTo = "/");
    esp_err_t buildOtaHtml(PsychicRequest *request, PsychicResponse* resp, bool debug = false);
#ifndef NUKI_HUB_UPDATER
    void printOtaForm(PsychicStreamResponse* response, const char* channel, const char* compareTo, const char* sameBuild, const char* confirmMessage, const char* buttonClass, const char* label, const char* channelValue);
    void printOtaImageForm(PsychicStreamResponse* response, bool keep, const char* label, const char* confirmMessage);
    bool psramModuleSuspected(OtaImage recommendedImage);
#endif
    esp_err_t sendCss(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t sendJs(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t sendStatic(PsychicResponse* resp, const char* contentType, const uint8_t* content, size_t length);
    esp_err_t sendWebSerial(PsychicRequest *request, PsychicResponse* resp);
    esp_err_t sendFavicon(PsychicRequest *request, PsychicResponse* resp);
    void createSsidList();
    void buildHtmlHeader(PsychicStreamResponse *response, const String& additionalHeader = "", const String& bodyAttributes = "");
    void buildHtmlFooter(PsychicStreamResponse *response);
    static String htmlEscape(const char* value);
    void waitAndProcess(const bool blocking, const uint32_t duration);
    esp_err_t handleOtaUpload(PsychicRequest *request, const String& filename, uint64_t index, uint8_t *data, size_t len, bool final);
    void printDisabledCheckBox(PsychicStreamResponse *response, const char *description);
    void printCheckBox(PsychicStreamResponse *response, const char* token, const char* description, const bool value, const char* htmlClass);
#ifndef CONFIG_IDF_TARGET_ESP32H2
    esp_err_t buildWifiConnectHtml(PsychicRequest *request, PsychicResponse* resp);
    bool processWiFi(PsychicRequest *request, PsychicResponse* resp, String& message);

#endif
    void printInputField(PsychicStreamResponse *response, const char* token, const char* description, const char* value, const size_t& maxLength, const char* args, const bool& isPassword = false, const bool& showLengthRestriction = false);
    void printInputField(PsychicStreamResponse *response, const char* token, const char* description, const int value, size_t maxLength, const char* args);

    PsychicHttpServer* _psychicServer = nullptr;
    NukiNetwork* _network = nullptr;
    Preferences* _preferences = nullptr;
    ImportExport* _importExport = nullptr;
    WebSessionProvider* _sessionProvider = nullptr;

    char _credUser[31] = {0};
    char _credPassword[31] = {0};
    bool _allowRestartToPortal = false;
    bool _isSSL = false;
    char _assetVersion[9] = "0";
    uint8_t _partitionType = 0;
    size_t _otaContentLen = 0;
    bool _otaRejected = false;
    String _hostname;
    bool _duoEnabled = false;
    bool _bypassGPIO = false;
    bool _newBypass = false;
    String _pendingApprovalBody;
    String _pendingApprovalIP;
    String _pendingApprovalToken;
    std::atomic<int64_t> _pendingApprovalTs{0};
    std::atomic<bool> _pendingApprovalExpireQueued{false};
    static constexpr int64_t PENDING_APPROVAL_TIMEOUT_MS = 300000;
    static void expirePendingApprovalWork(void* arg);
    bool pendingApprovalTokenMatches(PsychicRequest *request);
    void printPendingApprovalToken(PsychicStreamResponse* response);
    int _bypassGPIOHigh = -1;
    int _bypassGPIOLow = -1;
};
