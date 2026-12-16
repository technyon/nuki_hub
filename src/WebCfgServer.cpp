#include "WebCfgServer.h"
#include "WebCfgServerConstants.h"
#include "PreferencesKeys.h"
#include "Logger.h"
#include "RestartReason.h"
#include "util/CertUtil.h"
#include <esp_task_wdt.h>
#include "FS.h"
#include "SPIFFS.h"
#include "esp_random.h"
#include "esp_rom_crc.h"
#if defined(CONFIG_SOC_SPIRAM_SUPPORTED) && defined(CONFIG_SPIRAM)
#include "esp_psram.h"
#endif
#include "util/LowMemory.h"
#ifdef NUKI_HUB_HTTPS_SERVER
#include "util/SSLCert.hpp"
#endif
#ifndef CONFIG_IDF_TARGET_ESP32H2
#include <esp_wifi.h>
#include <WiFi.h>
#endif
#include <Update.h>
#include "driver/gpio.h"

extern const uint8_t x509_crt_imported_bundle_bin_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t x509_crt_imported_bundle_bin_end[]   asm("_binary_x509_crt_bundle_end");
extern bool timeSynced;


#ifndef NUKI_HUB_UPDATER
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include "ArduinoJson.h"
#include <freertos/queue.h>

// WebsocketMessage and wsMessages are declared in MqttLogger.h (included via
// Logger.h) and defined in main.cpp, so the logging path can enqueue lines that
// updateWebSerial() broadcasts from the httpd task.

WebCfgServer::WebCfgServer(NukiWrapper* nuki, NukiOpenerWrapper* nukiOpener, NukiNetwork* network, Gpio* gpio, Preferences* preferences, bool allowRestartToPortal, uint8_t partitionType, PsychicHttpServer* psychicServer, ImportExport* importExport)
    : _nuki(nuki),
      _nukiOpener(nukiOpener),
      _network(network),
      _gpio(gpio),
      _preferences(preferences),
      _allowRestartToPortal(allowRestartToPortal),
      _partitionType(partitionType),
      _psychicServer(psychicServer),
      _importExport(importExport)
#else
WebCfgServer::WebCfgServer(NukiNetwork* network, Preferences* preferences, bool allowRestartToPortal, uint8_t partitionType, PsychicHttpServer* psychicServer, ImportExport* importExport)
    : _network(network),
      _preferences(preferences),
      _allowRestartToPortal(allowRestartToPortal),
      _partitionType(partitionType),
      _psychicServer(psychicServer),
      _importExport(importExport)
#endif
{
    _hostname = _preferences->getString(preference_hostname, "");
    String str = _preferences->getString(preference_cred_user, "");
    str = _preferences->getString(preference_cred_user, "");
    _isSSL = (psychicServer->getPort() == 443);
    uint32_t assetCrc = esp_rom_crc32_le(0, stylecss, sizeof(stylecss));
    assetCrc = esp_rom_crc32_le(assetCrc, appjs, sizeof(appjs));
    snprintf(_assetVersion, sizeof(_assetVersion), "%08lx", (unsigned long)assetCrc);

    _duoEnabled = _importExport->getDuoEnabled();
    _bypassGPIO = _importExport->getBypassGPIOEnabled();
    _bypassGPIOHigh = _importExport->getBypassGPIOHigh();
    _bypassGPIOLow = _importExport->getBypassGPIOLow();

    _sessionProvider = new WebSessionProvider(_preferences, _importExport);

    if(str.length() > 0)
    {
        memset(&_credUser, 0, sizeof(_credUser));
        memset(&_credPassword, 0, sizeof(_credPassword));

        memcpy(&_credUser, str.c_str(), str.length());

        str = _preferences->getString(preference_cred_password, "");
        memcpy(&_credPassword, str.c_str(), str.length());

        if (_preferences->getInt(preference_http_auth_type, 0) == 2)
        {
            _sessionProvider->loadSessions();
        }

        if (_duoEnabled)
        {
            _sessionProvider->loadSessions(1);
        }

        if (_importExport->getTOTPEnabled())
        {
            _sessionProvider->loadSessions(2);
        }
    }
    _confirmCode = generateConfirmCode();

#ifndef NUKI_HUB_UPDATER
    _brokerConfigured = _preferences->getString(preference_mqtt_broker).length() > 0 && _preferences->getInt(preference_mqtt_broker_port) > 0;
#endif
}

void WebCfgServer::initialize()
{
    //_psychicServer->onOpen([&](PsychicClient* client) { Log->printf("[http] connection #%u connected from %s\n", client->socket(), client->localIP().toString().c_str()); });
    //_psychicServer->onClose([&](PsychicClient* client) { Log->printf("[http] connection #%u closed from %s\n", client->socket(), client->localIP().toString().c_str()); });

    _psychicServer->on("/style.css", HTTP_GET, [&](PsychicRequest *request, PsychicResponse* resp)
    {
        return sendCss(request, resp);
    });

    _psychicServer->on("/app.js", HTTP_GET, [&](PsychicRequest *request, PsychicResponse* resp)
    {
        return sendJs(request, resp);
    });

    if(_preferences->getBool(preference_webserial_enabled, false) && !lowMemoryMode())
    {
#ifndef NUKI_HUB_UPDATER
        if (websocketHandler == nullptr)
        {
            websocketHandler = new PsychicWebSocketHandler;
        }

        _psychicServer->on("/webserial", HTTP_GET, [&](PsychicRequest *request, PsychicResponse* resp)
        {
            int authReq = doAuthentication(request);

            switch (authReq)
            {
            case 0:
                return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 1:
                return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 2:
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/get?page=login");
                break;
            case 3:
            case 5:
            case 4:
            default:
                break;
            }

            return sendWebSerial(request, resp);
        });

        //prepare our message queue (log lines can burst, so keep some headroom)
        wsMessages = xQueueCreate(32, sizeof(WebsocketMessage));
        if (wsMessages == 0)
        {
            Log->printf("Failed to create queue= %p\n", wsMessages);
        }

        websocketHandler->onOpen([](PsychicWebSocketClient *client)
        {
            webSerialClientCount++;
            Log->printf("[socket] connection #%u connected from %s\n", client->socket(), client->remoteIP().toString().c_str());
            client->sendMessage("NukiHub WebSerial started");
        });
        websocketHandler->onFrame([](PsychicWebSocketRequest *request, httpd_ws_frame *frame)
        {
            if(strcmp((char *)frame->payload, "ping") == 0)
            {
                WebsocketMessage wm;
                wm.socket = request->client()->socket();
                wm.len = frame->len;
                wm.buffer = (char *)malloc(frame->len);

                if (wm.buffer == NULL)
                {
                    Log->printf("Queue message: unable to allocate %d bytes\n", frame->len);
                    return ESP_FAIL;
                }

                memcpy(wm.buffer, "pong", frame->len);

                if (xQueueSend(wsMessages, &wm, 1) != pdTRUE)
                {
                    Log->printf("[socket] queue full #%d\n", wm.socket);
                    free(wm.buffer);
                }

                if (!uxQueueSpacesAvailable(wsMessages))
                {
                    return request->reply("Queue Full");
                }
            }
            else
            {
                Log->printf("[socket] #%d sent: %s\n", request->client()->socket(), (char *)frame->payload);
            }
            return ESP_OK;
        });
        websocketHandler->onClose([](PsychicWebSocketClient *client)
        {
            if (webSerialClientCount > 0)
            {
                webSerialClientCount--;
            }
            Log->printf("[socket] connection #%u closed from %s\n", client->socket(), client->remoteIP().toString().c_str());
        });

        _psychicServer->on("/ws", websocketHandler);
#endif

    }

    _psychicServer->on("/favicon.ico", HTTP_GET, [&](PsychicRequest *request, PsychicResponse* resp)
    {
        return sendFavicon(request, resp);
    });

    if(_network->isApOpen())
    {
#ifndef CONFIG_IDF_TARGET_ESP32H2
        _psychicServer->on("/get", HTTP_GET, [&](PsychicRequest *request, PsychicResponse* resp)
        {
            String value = "";
            if(request->hasParam("page"))
            {
                const PsychicWebParameter* p = request->getParam("page");
                if(p->value() != "")
                {
                    value = p->value();
                }
            }
            if (value != "login")
            {
                int authReq = doAuthentication(request);

                switch (authReq)
                {
                case 0:
                    return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
                    break;
                case 1:
                    return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
                    break;
                case 2:
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/get?page=login");
                    break;
                case 4:
                default:
                    break;
                }
            }
            if (value == "login")
            {
                return buildLoginHtml(request, resp);
            }
            else
            {
                Log->println("Page not found, loading index");
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/");
            }
        });

        _psychicServer->on("/post", HTTP_POST, [&](PsychicRequest *request, PsychicResponse* resp)
        {
            String value = "";
            if(request->hasParam("page"))
            {
                const PsychicWebParameter* p = request->getParam("page");
                if(p->value() != "")
                {
                    value = p->value();
                }
            }

            if(value != "login")
            {
                int authReq = doAuthentication(request);

                switch (authReq)
                {
                case 0:
                    return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
                    break;
                case 1:
                    return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
                    break;
                case 2:
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/get?page=login");
                    break;
                    break;
                case 4:
                default:
                    break;
                }
            }

            if (value == "login")
            {
                bool loggedIn = processLogin(request, resp);
                if (loggedIn)
                {
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/");
                }
                else
                {
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/get?page=login");
                }
            }
#ifndef NUKI_HUB_UPDATER
            else if (value == "import")
            {
                String message = "";
                bool restart = processImport(request, resp, message);
                esp_err_t res = buildConfirmHtml(request, resp, message, 10, true);

                if(restart)
                {
                    waitAndProcess(true, 3000);
                    restartEsp(RestartReason::RequestedViaWebServer);
                }
                return res;
            }
#endif
            else
            {
                return buildWifiConnectHtml(request, resp);
            }
        });

        _psychicServer->on("/ssidlist", HTTP_GET, [&](PsychicRequest *request, PsychicResponse* resp)
        {
            return buildSSIDListHtml(request, resp);
        });
        _psychicServer->on("/savewifi", HTTP_POST, [&](PsychicRequest *request, PsychicResponse* resp)
        {
            int authReq = doAuthentication(request);

            switch (authReq)
            {
            case 0:
                return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 1:
                return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 2:
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/get?page=login");
                break;
            case 3:
            case 5:
            case 4:
            default:
                break;
            }

            String message = "";
            bool connected = processWiFi(request, resp, message);
            esp_err_t res = buildConfirmHtml(request, resp, message, 10, true);

            if(connected)
            {
                waitAndProcess(true, 3000);
                restartEsp(RestartReason::ReconfigureWifi);
                //abort();
            }
            return res;
        });
        _psychicServer->on("/reboot", HTTP_GET, [&](PsychicRequest *request, PsychicResponse* resp)
        {
            int authReq = doAuthentication(request);

            switch (authReq)
            {
            case 0:
                return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 1:
                return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 2:
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/get?page=login");
                break;
            case 3:
            case 5:
            case 4:
            default:
                break;
            }

            String value = "";
            if(request->hasParam("CONFIRMTOKEN"))
            {
                const PsychicWebParameter* p = request->getParam("CONFIRMTOKEN");
                if(p->value() != "")
                {
                    value = p->value();
                }
            }
            else
            {
                return buildConfirmHtml(request, resp, "No confirm code set.", 3, true);
            }

            if(value != _confirmCode)
            {
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/");
            }
            esp_err_t res = buildConfirmHtml(request, resp, "Rebooting...", 2, true);
            waitAndProcess(true, 1000);
            restartEsp(RestartReason::RequestedViaWebServer);
            return res;
        });
#endif
    }
    else
    {
        _psychicServer->on("/get", HTTP_GET, [&](PsychicRequest *request, PsychicResponse* resp)
        {
            String value = "";
            if(request->hasParam("page"))
            {
                const PsychicWebParameter* p = request->getParam("page");
                if(p->value() != "")
                {
                    value = p->value();
                }
            }

            bool adminKeyValid = false;
            if(value == "export" && timeSynced && request->hasParam("adminkey") && request->hasParam("totpkey") && _importExport->getTOTPEnabled())
            {
                String value2 = "";
                if(request->hasParam("adminkey"))
                {
                    const PsychicWebParameter* p = request->getParam("adminkey");
                    if(p->value() != "")
                    {
                        value2 = p->value();
                    }
                }
                String value3 = "";
                if(request->hasParam("totpkey"))
                {
                    const PsychicWebParameter* p = request->getParam("totpkey");
                    if(p->value() != "")
                    {
                        value3 = p->value();
                    }
                }
                if (value2.length() > 0 && value2 == _preferences->getString(preference_admin_secret, "") && _importExport->checkTOTP(&value3))
                {
                    adminKeyValid = true;
                }
            }

            if (!adminKeyValid && value != "status" && value != "login" && value != "duocheck" && value != "bypass")
            {
                int authReq = doAuthentication(request);

                switch (authReq)
                {
                case 0:
                    return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
                    break;
                case 1:
                    return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
                    break;
                case 2:
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/get?page=login");
                    break;
                case 3:
                    if (value != "duoauth")
                    {
                        resp->setCode(302);
                        resp->addHeader("Cache-Control", "no-cache");
                        return resp->redirect("/get?page=duoauth");
                    }
                    break;
                case 5:
                    if (value != "totp")
                    {
                        resp->setCode(302);
                        resp->addHeader("Cache-Control", "no-cache");
                        return resp->redirect("/get?page=totp");
                    }
                    break;
                case 4:
                default:
                    break;
                }
            }
            else if (value == "status")
            {
                if (doAuthentication(request) != 4)
                {
                    resp->setCode(200);
                    resp->setContentType("application/json");
                    resp->setContent("{}");
                    return resp->send();
                }
            }
            if (value == "login")
            {
                return buildLoginHtml(request, resp);
            }
            else if (value == "totp")
            {
                return buildTOTPHtml(request, resp, 0);
            }
            else if (value == "bypass")
            {
                return buildBypassHtml(request, resp);
            }
            else if (value == "newbypass" && _newBypass)
            {
                _newBypass = false;
                return buildConfirmHtml(request, resp, "Logged in using Bypass. New bypass: " + _preferences->getString(preference_bypass_secret, "") + " <br/><br/><a href=\"/\">Home page</a>", 3, false);
            }
            else if (value == "logout")
            {
                return logoutSession(request, resp);
            }
            else if (value == "duoauth")
            {
                return buildDuoHtml(request, resp, 0);
            }
            else if (value == "duocheck")
            {
                return buildDuoCheckHtml(request, resp);
            }
            else if (value == "coredump")
            {
                return buildCoredumpHtml(request, resp);
            }
            else if (value == "reboot")
            {
                String value2 = "";
                if(request->hasParam("CONFIRMTOKEN"))
                {
                    const PsychicWebParameter* p = request->getParam("CONFIRMTOKEN");
                    if(p->value() != "")
                    {
                        value2 = p->value();
                    }
                }
                else
                {
                    return buildConfirmHtml(request, resp, "No confirm code set.", 3, true);
                }

                if(value2 != _confirmCode)
                {
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/");
                }
                esp_err_t res = buildConfirmHtml(request, resp, "Rebooting...", 2, true);
                waitAndProcess(true, 1000);
                restartEsp(RestartReason::RequestedViaWebServer);
                return res;
            }
#ifndef NUKI_HUB_UPDATER
            else if (value == "restartservices")
            {
                String value2 = "";
                if(request->hasParam("CONFIRMTOKEN"))
                {
                    const PsychicWebParameter* p = request->getParam("CONFIRMTOKEN");
                    if(p->value() != "")
                    {
                        value2 = p->value();
                    }
                }
                else
                {
                    return buildConfirmHtml(request, resp, "No confirm code set.", 3, true);
                }

                if(value2 != _confirmCode)
                {
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/");
                }
                esp_err_t res = buildConfirmHtml(request, resp, "Restarting services...", 2, true);
                _network->setRestartServices(_restartServicesRequired == 1 ? false : true);
                _restartServicesRequired = 0;
                waitAndProcess(true, 1000);
                return res;
            }
            else if (value == "info")
            {
                return buildInfoHtml(request, resp);
            }
            else if (value == "debugon")
            {
                _preferences->putBool(preference_enable_debug_mode, true);
                return buildConfirmHtml(request, resp, "Debug On", 3, true);
            }
            else if (value == "debugoff")
            {
                _preferences->putBool(preference_enable_debug_mode, false);
                return buildConfirmHtml(request, resp, "Debug Off", 3, true);
            }
            else if (value == "hidestep")
            {
                if(request->hasParam("CONFIRMTOKEN") && request->getParam("CONFIRMTOKEN")->value() == _confirmCode && request->hasParam("step"))
                {
                    int step = request->getParam("step")->value().toInt();
                    if(step >= 0 && step < 4)
                    {
                        _preferences->putInt(preference_setup_hidden, _preferences->getInt(preference_setup_hidden, 0) | (1 << step));
                    }
                }
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/");
            }
            else if (value == "otaimage")
            {
                if(request->hasParam("CONFIRMTOKEN") && request->getParam("CONFIRMTOKEN")->value() == _confirmCode && request->hasParam("keep"))
                {
                    if(request->getParam("keep")->value() == "1")
                    {
                        String reason;
                        OtaImage recommendedImage = OtaImages::recommended(_network->networkDeviceType() == NetworkDeviceType::GL_S10, reason);
                        _preferences->putString(preference_ota_image_keep, OtaImages::name(recommendedImage));
                    }
                    else
                    {
                        _preferences->remove(preference_ota_image_keep);
                    }
                }
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/get?page=ota");
            }
            else if (value == "export")
            {
                if(!_preferences->getBool(preference_cred_duo_approval, false) || (!_importExport->getTOTPEnabled() && !_duoEnabled))
                {
                    return sendSettings(request, resp);
                }

                if(adminKeyValid)
                {
                    return sendSettings(request, resp, true);
                }

                if(_importExport->_sessionsOpts[request->client()->remoteIP().toString() + "approve"])
                {
                    _importExport->_sessionsOpts[request->client()->remoteIP().toString() + "approve"] = false;
                    return sendSettings(request, resp);
                }
                else if(timeSynced && request->hasParam("totpkey") && _importExport->getTOTPEnabled())
                {
                    const PsychicWebParameter* pass = request->getParam("totpkey");
                    if(pass->value() != "")
                    {
                        String totpkey = pass->value();
                        if (_importExport->checkTOTP(&totpkey))
                        {
                            _importExport->_sessionsOpts[request->client()->remoteIP().toString() + "approve"] = false;
                            return sendSettings(request, resp);
                        }
                    }
                }

                if(useTOTP(request))
                {
                    return buildTOTPHtml(request, resp, 1);
                }
                else
                {
                    return buildDuoHtml(request, resp, 1);
                }
            }
            else if (value == "impexpcfg")
            {
                return buildImportExportHtml(request, resp);
            }
            else if (value == "status")
            {
                return buildStatusHtml(request, resp);
            }
            else if (value == "acclvl")
            {
                return buildAccLvlHtml(request, resp);
            }
            else if (value == "custntw")
            {
                return buildCustomNetworkConfigHtml(request, resp);
            }
            else if (value == "advanced")
            {
                return buildAdvancedConfigHtml(request, resp);
            }
            else if (value == "cred")
            {
                return buildCredHtml(request, resp);
            }
            else if (value == "ntwconfig")
            {
                return buildNetworkConfigHtml(request, resp);
            }
            else if (value == "mqttconfig")
            {
                return buildMqttConfigHtml(request, resp);
            }
            else if (value == "mqttcaconfig")
            {
                return buildMqttSSLConfigHtml(request, resp, 0);
            }
            else if (value == "mqttcrtconfig")
            {
                return buildMqttSSLConfigHtml(request, resp, 1);
            }
            else if (value == "mqttkeyconfig")
            {
                return buildMqttSSLConfigHtml(request, resp, 2);
            }
            else if (value == "httpcrtconfig")
            {
                return buildHttpSSLConfigHtml(request, resp, 1);
            }
            else if (value == "httpkeyconfig")
            {
                return buildHttpSSLConfigHtml(request, resp, 2);
            }
            else if (value == "selfsignhttps")
            {
                return buildHttpSSLConfigHtml(request, resp, 3);
            }
            else if (value == "nukicfg")
            {
                return buildNukiConfigHtml(request, resp);
            }
            else if (value == "devices")
            {
                return buildDevicesHtml(request, resp);
            }
            else if (value == "gpiocfg")
            {
                return buildGpioConfigHtml(request, resp);
            }
            else if (value == "ledcfg" && _gpio->statusLed().running())
            {
                return buildStatusLedConfigHtml(request, resp);
            }
            else if (value == "ledcheck" && _gpio->statusLed().running())
            {
                _gpio->statusLed().checkColors(isParameterTrue(request, "LEDORDER"));
                return resp->send(200);
            }
#ifndef CONFIG_IDF_TARGET_ESP32H2
            else if (value == "wifi")
            {
                return buildConfigureWifiHtml(request, resp);
            }
            else if (value == "wifimanager")
            {
                String value2 = "";
                if(request->hasParam("CONFIRMTOKEN"))
                {
                    const PsychicWebParameter* p = request->getParam("CONFIRMTOKEN");
                    if(p->value() != "")
                    {
                        value2 = p->value();
                    }
                }
                else
                {
                    return buildConfirmHtml(request, resp, "No confirm code set.", 3, true);
                }
                if(value2 != _confirmCode)
                {
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/");
                }
                if(!_allowRestartToPortal)
                {
                    return buildConfirmHtml(request, resp, "Can't reset WiFi when network device is Ethernet", 3, true);
                }
                esp_err_t res = buildConfirmHtml(request, resp, "Restarting. Connect to ESP access point (\"NukiHub\" with password \"NukiHubESP32\") to reconfigure Wi-Fi.", 0);
                waitAndProcess(false, 1000);
                _network->reconfigureDevice();
                return res;
            }
#endif
#endif
            else if (value == "ota")
            {
                return buildOtaHtml(request, resp);
            }
            else if (value == "otadebug")
            {
                return buildOtaHtml(request, resp);
                //return buildOtaHtml(request, resp, true);
            }
            else if (value == "reboottoota")
            {
                String value2 = "";
                if(request->hasParam("CONFIRMTOKEN"))
                {
                    const PsychicWebParameter* p = request->getParam("CONFIRMTOKEN");
                    if(p->value() != "")
                    {
                        value2 = p->value();
                    }
                }
                else
                {
                    return buildConfirmHtml(request, resp, "No confirm code set.", 3, true);
                }

                if(value2 != _confirmCode)
                {
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/");
                }
                esp_err_t res = buildConfirmHtml(request, resp, "Rebooting to other partition...", 2, true);
#ifndef NUKI_HUB_UPDATER
                _gpio->statusLed().setUpdating();
#endif
                waitAndProcess(true, 1000);
                esp_ota_set_boot_partition(esp_ota_get_next_update_partition(NULL));
                restartEsp(RestartReason::OTAReboot);
                return res;
            }
            else if (value == "autoupdate")
            {
#ifndef NUKI_HUB_UPDATER
                return processUpdate(request, resp);
#else
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/");
#endif
            }
            else
            {
                Log->println("Page not found, loading index");
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/");
            }
        });
        _psychicServer->on("/post", HTTP_POST, [&](PsychicRequest *request, PsychicResponse* resp)
        {
            String value = "";
            if(request->hasParam("page"))
            {
                const PsychicWebParameter* p = request->getParam("page");
                if(p->value() != "")
                {
                    value = p->value();
                }
            }

            bool adminKeyValid = false;
            if(value == "import" && timeSynced && request->hasParam("adminkey") && request->hasParam("totpkey") && _importExport->getTOTPEnabled())
            {
                String value2 = "";
                if(request->hasParam("adminkey"))
                {
                    const PsychicWebParameter* p = request->getParam("adminkey");
                    if(p->value() != "")
                    {
                        value2 = p->value();
                    }
                }
                String value3 = "";
                if(request->hasParam("totpkey"))
                {
                    const PsychicWebParameter* p = request->getParam("totpkey");
                    if(p->value() != "")
                    {
                        value3 = p->value();
                    }
                }
                if (value2.length() > 0 && value2 == _preferences->getString(preference_admin_secret, "") && _importExport->checkTOTP(&value3))
                {
                    adminKeyValid = true;
                }
            }
            if(!adminKeyValid && value != "login" && value != "totp" && value != "bypass")
            {
                int authReq = doAuthentication(request);

                switch (authReq)
                {
                case 0:
                    return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
                    break;
                case 1:
                    return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
                    break;
                case 2:
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/get?page=login");
                    break;
                case 3:
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/get?page=duoauth");
                    break;
                case 5:
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/get?page=totp");
                    break;
                case 4:
                default:
                    break;
                }

                if(_preferences->getBool(preference_cred_duo_approval, false) && (_importExport->getTOTPEnabled() || _duoEnabled))
                {
                    if(!_importExport->_sessionsOpts[request->client()->remoteIP().toString() + "approve"])
                    {
                        bool approved = false;
                        if(timeSynced && request->hasParam("totpkey") && _importExport->getTOTPEnabled())
                        {
                            const PsychicWebParameter* pass = request->getParam("totpkey");
                            if(pass->value() != "")
                            {
                                String totpkey = pass->value();
                                if (_importExport->checkTOTP(&totpkey))
                                {
                                    _importExport->_sessionsOpts[request->client()->remoteIP().toString() + "approve"] = false;
                                    approved = true;
                                }
                            }
                        }
                        else if(!timeSynced && _importExport->getBypassEnabled() && isAuthenticated(request, 3))
                        {
                            _importExport->_sessionsOpts[request->client()->remoteIP().toString() + "approve"] = false;
                            approved = true;
                        }

                        if (approved)
                        {
                            restorePendingApprovalRequest(request, value);
                        }
                        else
                        {
                            int posttype = 3;

                            if (value == "import")
                            {
                                posttype = 2;
                            }

                            storePendingApprovalRequest(request);

                            if(useTOTP(request))
                            {

                                return buildTOTPHtml(request, resp, posttype);
                            }
                            else
                            {
                                return buildDuoHtml(request, resp, posttype);
                            }
                        }
                    }
                    else
                    {
                        _importExport->_sessionsOpts[request->client()->remoteIP().toString() + "approve"] = false;
                        restorePendingApprovalRequest(request, value);
                    }
                }
            }

            if (value == "login")
            {
                bool loggedIn = processLogin(request, resp);
                if (loggedIn)
                {
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/");
                }

                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/get?page=login");
            }
            if (value == "totp")
            {
                bool loggedIn = processTOTP(request, resp);
                if (loggedIn)
                {
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    return resp->redirect("/");
                }

                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/get?page=totp");
            }
            if (value == "bypass")
            {
                bool loggedIn = processBypass(request, resp);
                if (loggedIn)
                {
                    resp->setCode(302);
                    resp->addHeader("Cache-Control", "no-cache");
                    _newBypass = true;
                    return resp->redirect("/get?page=newbypass");
                }

                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/");
            }
#ifndef NUKI_HUB_UPDATER
            if (value == "savecfg")
            {
                String message = "";
                bool restart = processArgs(request, resp, message);
                if(request->hasParam("mqttssl"))
                {
                    return buildConfirmHtml(request, resp, message, 3, true, "/get?page=mqttconfig");
                }
                if(request->hasParam("httpssl"))
                {
                    return buildConfirmHtml(request, resp, message, 3, true, "/get?page=ntwconfig");
                }

                return buildConfirmHtml(request, resp, message, 3, true);
            }

            if (value == "savegpiocfg")
            {
                processGpioArgs(request, resp);
                esp_err_t res = buildConfirmHtml(request, resp, "Saving GPIO configuration. Restarting.", 3, true);
                Log->println("Restarting");
                waitAndProcess(true, 1000);
                restartEsp(RestartReason::GpioConfigurationUpdated);
                return res;
            }
            if (value == "saveledcfg" && _gpio->statusLed().running())
            {
                processStatusLedArgs(request);
                return buildConfirmHtml(request, resp, "Configuration saved.", 1, true, "/get?page=ledcfg");
            }
            if (value == "unpairlock")
            {
                return processUnpair(request, resp, false);
            }
            if (value == "unpairopener")
            {
                return processUnpair(request, resp, true);
            }
            if (value == "factoryreset")
            {
                return processFactoryReset(request, resp);
            }
            if (value == "import")
            {
                String message = "";
                bool restart = processImport(request, resp, message);

                if(adminKeyValid)
                {
                    resp->setCode(200);
                    resp->setContentType("application/json");
                    resp->setContent("{ \"result\": \"success\"}");
                    esp_err_t res = resp->send();
                    if(restart)
                    {
                        restartEsp(RestartReason::RequestedViaWebServer);
                    }
                    return res;
                }

                esp_err_t res = buildConfirmHtml(request, resp, message, 10, true);
                if(restart)
                {
                    waitAndProcess(true, 3000);
                    restartEsp(RestartReason::RequestedViaWebServer);
                }
                return res;
            }
#endif
            else
            {
#ifndef CONFIG_IDF_TARGET_ESP32H2
                if(!_network->isApOpen())
                {
#endif
#ifndef NUKI_HUB_UPDATER
                    return buildHtml(request, resp);
#else
                    return buildOtaHtml(request, resp);
#endif
#ifndef CONFIG_IDF_TARGET_ESP32H2
                }

                return buildWifiConnectHtml(request, resp);
#endif
            }
        });

        PsychicUploadHandler *updateHandler = new PsychicUploadHandler();
        updateHandler->onUpload([&](PsychicRequest *request, const String& filename, uint64_t index, uint8_t *data, size_t len, bool last)
        {
            int authReq = doAuthentication(request);

            switch (authReq)
            {
            case 0:
                return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 1:
                return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 2:
                return ESP_FAIL;
            case 3:
                return ESP_FAIL;
            case 5:
                return ESP_FAIL;
            case 4:
            default:
                break;
            }
            return handleOtaUpload(request, filename, index, data, len, last);
        });

        updateHandler->onRequest([&](PsychicRequest* request, PsychicResponse* resp)
        {
            int authReq = doAuthentication(request);

            switch (authReq)
            {
            case 0:
                return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 1:
                return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
                break;
            case 2:
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/get?page=login");
                break;
            case 3:
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/get?page=duoauth");
                break;
            case 5:
                resp->setCode(302);
                resp->addHeader("Cache-Control", "no-cache");
                return resp->redirect("/get?page=totp");
                break;
            case 4:
            default:
                break;
            }

            if (_otaRejected)
            {
                // Nothing was written, so there is no reason to restart.
                _otaRejected = false;
                resp->setCode(400);
                resp->setContentType("text/plain");
                resp->setContent("Wrong file: Nuki Hub is uploaded from the updater, the updater from Nuki Hub. Nothing was written.");
                return resp->send();
            }

            String result;
            if (!Update.hasError())
            {
                Log->print("Update code or data OK Update.errorString() ");
                Log->println(Update.errorString());
                result = "<b style='color:green'>Update OK.</b>";
                resp->setCode(200);
                resp->setContentType("text/html");
                resp->setContent(result.c_str());
                esp_err_t res = resp->send();
                waitAndProcess(true, 500); // let the response reach the browser
                restartEsp(RestartReason::OTACompleted);
                return res;
            }
            else
            {
                result = " Update.errorString() " + String(Update.errorString());
                Log->print("ERROR : error ");
                Log->println(result.c_str());
                resp->setCode(500);
                resp->setContentType("text/html");
                resp->setContent(result.c_str());
                esp_err_t res = resp->send();
                waitAndProcess(true, 500); // let the response reach the browser
                restartEsp(RestartReason::OTAAborted);
                return res;
            }
        });

        _psychicServer->on("/uploadota", HTTP_POST, updateHandler);
        //Update.onProgress(printProgress);
    }

    _psychicServer->on("/", HTTP_GET, [&](PsychicRequest *request, PsychicResponse* resp)
    {
        int authReq = doAuthentication(request);

        switch (authReq)
        {
        case 0:
            return request->requestAuthentication(BASIC_AUTH, "Nuki Hub", "You must log in.");
            break;
        case 1:
            return request->requestAuthentication(DIGEST_AUTH, "Nuki Hub", "You must log in.");
            break;
        case 2:
            resp->setCode(302);
            resp->addHeader("Cache-Control", "no-cache");
            return resp->redirect("/get?page=login");
            break;
        case 3:
            resp->setCode(302);
            resp->addHeader("Cache-Control", "no-cache");
            return resp->redirect("/get?page=duoauth");
            break;
        case 5:
            resp->setCode(302);
            resp->addHeader("Cache-Control", "no-cache");
            return resp->redirect("/get?page=totp");
            break;
        case 4:
        default:
            break;
        }

#ifndef CONFIG_IDF_TARGET_ESP32H2
        if(!_network->isApOpen())
        {
#endif
#ifndef NUKI_HUB_UPDATER
            return buildHtml(request, resp);
#else
            return buildOtaHtml(request, resp);
#endif
#ifndef CONFIG_IDF_TARGET_ESP32H2
        }
        else
        {
            return buildWifiConnectHtml(request, resp);
        }
#endif
    });

}

void WebCfgServer::printDisabledCheckBox(PsychicStreamResponse *response, const char *description)
{
    response->print("<tr><td>");
    response->print(description);
    response->print("</td><td><input type=\"checkbox\" disabled></td></tr>");
}

void WebCfgServer::printCheckBox(PsychicStreamResponse *response, const char *token, const char *description, const bool value, const char *htmlClass)
{
    response->print("<tr><td>");
    response->print(description);
    response->print("</td><td>");

    response->print("<input type=\"hidden\" name=\"");
    response->print(token);
    response->print("\" value=\"0\">");

    response->print("<input type=\"checkbox\" name=\"");
    response->print(token);
    response->print("\"");
    if(strcmp(htmlClass, "") != 0)
    {
        response->print(" class=\"");
        response->print(htmlClass);
        response->print("\"");
    }
    response->print(" value=\"1\"");
    response->print(value ? " checked" : "");
    response->print("></td></tr>");
}

void WebCfgServer::buildHtmlHeader(PsychicStreamResponse *response, const String& additionalHeader, const String& bodyAttributes)
{
    response->print("<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">");
    response->print("<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">");
    if(additionalHeader.length() > 0)
    {
        response->print(additionalHeader);
    }
    response->print("<link rel=\"stylesheet\" href=\"/style.css?v=");
    response->print(_assetVersion);
    response->print("\"><script src=\"/app.js?v=");
    response->print(_assetVersion);
    response->print("\" defer></script>");
    response->print("<title>Nuki Hub</title></head><body");
    if(bodyAttributes.length() > 0)
    {
        response->print(" ");
        response->print(bodyAttributes);
    }
    response->print("><header class=\"top\"><a class=\"brand\" href=\"/\"><img src=\"/favicon.ico\" alt=\"\" width=\"22\" height=\"22\">Nuki Hub</a>");
    if(_hostname.length() > 0)
    {
        response->print("<span class=\"host\">");
        response->print(htmlEscape(_hostname.c_str()));
        response->print("</span>");
    }
    response->print("<span class=\"version\">");
    response->print(NUKI_HUB_VERSION);
    response->print("</span><nav><a href=\"/\">Overview</a>");
#ifndef NUKI_HUB_UPDATER
    if(!_network->isApOpen())
    {
        response->print("<a href=\"/get?page=info\">Info</a>");
    }
#endif
    if(_preferences->getInt(preference_http_auth_type, 0) == 2)
    {
        response->print("<a href=\"/get?page=logout\">Logout</a>");
    }
    response->print("</nav></header><main>");
}

void WebCfgServer::buildHtmlFooter(PsychicStreamResponse *response)
{
    response->print("</main></body></html>");
}

void WebCfgServer::waitAndProcess(const bool blocking, const uint32_t duration)
{
    int64_t timeout = esp_timer_get_time() + (duration * 1000);
    while(esp_timer_get_time() < timeout)
    {
        if(blocking)
        {
            delay(10);
        }
        else
        {
            espDelayAck(50);
        }
    }
}

esp_err_t WebCfgServer::buildConfirmHtml(PsychicRequest *request, PsychicResponse* resp, const String &message, uint32_t redirectDelay, bool redirect, String redirectTo)
{
    PsychicStreamResponse response(resp, "text/html");
    response.beginSend();
    String header = "<meta http-equiv=\"Refresh\" content=\"" + String(redirectDelay) + "; url=" + (redirect ? redirectTo : String("/")) + "\">";
    buildHtmlHeader(&response, header);
    response.print("<div class=\"card\">");
    response.print(message);
    response.print("</div>");
    buildHtmlFooter(&response);
    return response.endSend();
}

esp_err_t WebCfgServer::sendCss(PsychicRequest* request, PsychicResponse* resp)
{
    return sendStatic(resp, "text/css", stylecss, sizeof(stylecss));
}

esp_err_t WebCfgServer::sendJs(PsychicRequest* request, PsychicResponse* resp)
{
    return sendStatic(resp, "application/javascript", appjs, sizeof(appjs));
}

esp_err_t WebCfgServer::sendStatic(PsychicResponse* resp, const char* contentType, const uint8_t* content, size_t length)
{
    resp->addHeader("Cache-Control", "public, max-age=86400");
    resp->addHeader("Content-Encoding", "gzip");
    resp->setCode(200);
    resp->setContentType(contentType);
    resp->setContent(content, length);
    return resp->send();
}

void WebCfgServer::storePendingApprovalRequest(PsychicRequest *request)
{
    // The TOTP/Duo approval page only posts back the approval itself (totpkey/submit).
    // Keep the original form data so it can be applied once the operation is approved.
    // A mistyped TOTP code or the Duo re-post is such an approval request (no "page"):
    // it must not replace the stored form, otherwise the next valid code saves nothing.
    if(request->hasParam("totpkey") || !request->hasParam("page"))
    {
        return;
    }

    clearPendingApprovalRequest();

    if(request->method() != HTTP_POST || !request->contentType().startsWith("application/x-www-form-urlencoded"))
    {
        return;
    }

    // One pending form at a time, bound to the browser (remote) address that submitted it
    // and to the approval page by a random token, which the TOTP/Duo page posts back.
    char token[33];
    for(int i = 0; i < 4; i++)
    {
        snprintf(token + (i * 8), 9, "%08lx", (unsigned long int)esp_random());
    }
    _pendingApprovalBody = request->body();
    _pendingApprovalIP = request->client()->remoteIP().toString();
    _pendingApprovalToken = token;
    _pendingApprovalTs = espMillis();
}

bool WebCfgServer::pendingApprovalTokenMatches(PsychicRequest *request)
{
    if(_pendingApprovalToken.length() == 0 || !request->hasParam("approvaltoken"))
    {
        return false;
    }
    const String& received = request->getParam("approvaltoken")->value();
    if(received.length() != _pendingApprovalToken.length())
    {
        return false;
    }
    // Constant-time comparison
    uint8_t diff = 0;
    for(size_t i = 0; i < received.length(); i++)
    {
        diff |= (uint8_t)received[i] ^ (uint8_t)_pendingApprovalToken[i];
    }
    return diff == 0;
}

void WebCfgServer::printPendingApprovalToken(PsychicStreamResponse* response)
{
    if(_pendingApprovalToken.length() > 0)
    {
        response->print((String)"<input type=\"hidden\" name=\"approvaltoken\" value=\"" + _pendingApprovalToken + "\">");
    }
}

void WebCfgServer::restorePendingApprovalRequest(PsychicRequest *request, String& page)
{
    if(_pendingApprovalBody.length() == 0)
    {
        return;
    }

    // Only a request coming from the approval page for this form may use it: same token
    // and same browser address. Anything else (e.g. a single POST with a valid totpkey,
    // the one-time bypass) discards the stored form instead of merging it in.
    if(!pendingApprovalTokenMatches(request) || _pendingApprovalIP != request->client()->remoteIP().toString() || espMillis() - _pendingApprovalTs > PENDING_APPROVAL_TIMEOUT_MS)
    {
        clearPendingApprovalRequest();
        return;
    }

    // Split the stored body first: forms send checkboxes twice (hidden "0" + checkbox "1"),
    // so every occurrence has to be restored, not only the first one.
    std::vector<std::pair<String, String>> stored;
    size_t start = 0;
    while(start < _pendingApprovalBody.length())
    {
        int end = _pendingApprovalBody.indexOf('&', start);
        if(end < 0)
        {
            end = _pendingApprovalBody.length();
        }
        int equal = _pendingApprovalBody.indexOf('=', start);
        if(equal < 0 || equal > end)
        {
            equal = end;
        }
        String rawName = _pendingApprovalBody.substring(start, equal);
        String rawValue = equal + 1 < end ? _pendingApprovalBody.substring(equal + 1, end) : String();
        if(rawName.length() > 0)
        {
            stored.emplace_back(rawName, rawValue);
        }
        start = end + 1;
    }

    // Parameters sent with the approval itself (e.g. totpkey) take precedence
    std::vector<bool> skip;
    skip.reserve(stored.size());
    for(const auto& param : stored)
    {
        skip.push_back(request->hasParam(urlDecode(param.first.c_str()).c_str()));
    }

    for(size_t i = 0; i < stored.size(); i++)
    {
        if(!skip[i])
        {
            request->addParam(stored[i].first, stored[i].second, true, true);
        }
    }

    clearPendingApprovalRequest();

    if(request->hasParam("page"))
    {
        page = request->getParam("page")->value();
    }
}

void WebCfgServer::clearPendingApprovalRequest()
{
    _pendingApprovalTs = 0;
    // Release the memory: the stored form can contain passwords and PINs
    _pendingApprovalBody = String();
    _pendingApprovalIP = String();
    _pendingApprovalToken = String();
}

void WebCfgServer::expirePendingApprovalRequest()
{
    // Called from the network task. The stored form is owned by the httpd task,
    // so the actual clearing is queued as httpd work.
    const int64_t ts = _pendingApprovalTs;
    if(ts == 0 || espMillis() - ts <= PENDING_APPROVAL_TIMEOUT_MS || _psychicServer->server == nullptr)
    {
        return;
    }
    if(_pendingApprovalExpireQueued.exchange(true))
    {
        return;
    }
    if(httpd_queue_work(_psychicServer->server, expirePendingApprovalWork, this) != ESP_OK)
    {
        _pendingApprovalExpireQueued = false;
    }
}

void WebCfgServer::expirePendingApprovalWork(void* arg)
{
    WebCfgServer* server = static_cast<WebCfgServer*>(arg);
    const int64_t ts = server->_pendingApprovalTs;
    if(ts != 0 && espMillis() - ts > PENDING_APPROVAL_TIMEOUT_MS)
    {
        server->clearPendingApprovalRequest();
    }
    server->_pendingApprovalExpireQueued = false;
}

String WebCfgServer::htmlEscape(const char* value)
{
    String escaped;
    escaped.reserve(strlen(value) + 8);
    for(const char* p = value; *p != '\0'; ++p)
    {
        switch(*p)
        {
        case '&':
            escaped += "&amp;";
            break;
        case '<':
            escaped += "&lt;";
            break;
        case '>':
            escaped += "&gt;";
            break;
        case '"':
            escaped += "&quot;";
            break;
        case '\'':
            escaped += "&#39;";
            break;
        default:
            escaped += *p;
        }
    }
    return escaped;
}

esp_err_t WebCfgServer::sendFavicon(PsychicRequest* request, PsychicResponse* resp)
{
    resp->addHeader("Cache-Control", "public, max-age=604800");
    resp->setCode(200);
    resp->setContentType("image/png");
    resp->setContent((const uint8_t *)favicon_32x32, sizeof(favicon_32x32));
    return resp->send();
}

String WebCfgServer::generateConfirmCode()
{
    int code = random(1000,9999);
    return String(code);
}

void WebCfgServer::printInputField(PsychicStreamResponse* response,
                                   const char *token,
                                   const char *description,
                                   const char *value,
                                   const size_t& maxLength,
                                   const char *args,
                                   const bool& isPassword,
                                   const bool& showLengthRestriction)
{
    char maxLengthStr[20];

    itoa(maxLength, maxLengthStr, 10);

    response->print("<tr><td>");
    response->print(description);

    if(showLengthRestriction)
    {
        response->print(" (Max. ");
        response->print(maxLength);
        response->print(" characters)");
    }

    response->print("</td><td>");
    response->print("<input type=");
    response->print(isPassword ? "\"password\"" : "\"text\"");
    if(strcmp(args, "") != 0)
    {
        response->print(" ");
        response->print(args);
    }
    if(strcmp(value, "") != 0)
    {
        response->print(" value=\"");
        response->print(htmlEscape(value));
        response->print("\"");
    }
    response->print(" name=\"");
    response->print(token);
    response->print("\" maxlength=\"");
    response->print(maxLengthStr);
    response->print("\">");
    response->print("</td></tr>");
}

void WebCfgServer::printInputField(PsychicStreamResponse *response,
                                   const char *token,
                                   const char *description,
                                   const int value,
                                   size_t maxLength,
                                   const char *args)
{
    char valueStr[20];
    itoa(value, valueStr, 10);
    printInputField(response, token, description, valueStr, maxLength, args);
}

#ifndef NUKI_HUB_UPDATER
esp_err_t WebCfgServer::sendWebSerial(PsychicRequest* request, PsychicResponse* resp)
{
    // escaped by https://www.cescaper.com/
    resp->addHeader("Cache-Control", "public, max-age=3600");
    resp->addHeader("Content-Encoding", "gzip");
    resp->setCode(200);
    resp->setContentType("text/html");
    resp->setContent((const uint8_t *)WEBSERIAL_HTML, sizeof(WEBSERIAL_HTML));
    return resp->send();
}

void WebCfgServer::updateWebSerial()
{
    // Called from the network task. The queue is drained as httpd work, because
    // sendAll()/getClient() walk the websocket client list that the httpd task
    // modifies (and frees entries of) on connect/disconnect.
    if (websocketHandler == nullptr || wsMessages == nullptr || _psychicServer->server == nullptr)
    {
        return;
    }
    if (uxQueueMessagesWaiting(wsMessages) == 0 || _webSerialDrainQueued.exchange(true))
    {
        return; // nothing to send, or a drain is already pending
    }
    if (httpd_queue_work(_psychicServer->server, drainWebSerialWork, this) != ESP_OK)
    {
        _webSerialDrainQueued = false;
    }
}

void WebCfgServer::drainWebSerialWork(void* arg)
{
    WebCfgServer* self = static_cast<WebCfgServer*>(arg);
    self->drainWebSerialQueue();
    self->_webSerialDrainQueued = false;
}

void WebCfgServer::drainWebSerialQueue()
{
    WebsocketMessage message;
    while (xQueueReceive(wsMessages, &message, 0) == pdTRUE)
    {
        if (message.socket == -1)
        {
            // Log line: broadcast to every connected WebSerial client.
            websocketHandler->sendAll(HTTPD_WS_TYPE_TEXT, message.buffer, message.len);
            free(message.buffer);
            continue;
        }

        PsychicWebSocketClient *client = websocketHandler->getClient(message.socket);
        if (client == NULL)
        {
            Log->printf("[socket] client #%d bad, skipping\n", message.socket);
            free(message.buffer);
            continue;
        }

        client->sendMessage(HTTPD_WS_TYPE_TEXT, message.buffer, message.len);
        free(message.buffer);
    }
}

esp_err_t WebCfgServer::buildHtml(PsychicRequest *request, PsychicResponse* resp)
{
    PsychicStreamResponse response(resp, "text/html");
    response.beginSend();
    buildHtmlHeader(&response, "", "data-status=\"/get?page=status\"");
    if(_rebootRequired || _restartServicesRequired > 0)
    {
        response.print("<div class=\"banner danger\">Reboot required to apply settings</div>");
    }
#ifdef DEBUG_NUKIHUB
    response.print("<div class=\"banner danger\">Running debug build, switch to release build as soon as possible</div>");
#endif
#ifndef NUKI_HUB_UPDATER
    bool devicePaired = (_nuki != nullptr && _nuki->isPaired()) || (_nukiOpener != nullptr && _nukiOpener->isPaired());
    bool loginSet = _preferences->getString(preference_cred_user, "").length() > 0;
    bool devicesChosen = devicePaired || _preferences->getBool(preference_devices_chosen, false);
    const char* stepTitles[] = {"Connect an MQTT broker", "Choose your Nuki devices", "Pair the device (hold its button until the ring lights up)", "Protect this configurator with a login"};
    const char* stepPaths[] = {"/get?page=mqttconfig", "/get?page=devices", "/get?page=nukicfg", "/get?page=cred"};
    bool stepDone[] = {_brokerConfigured, devicesChosen, devicePaired, loginSet};
    int hiddenSteps = _preferences->getInt(preference_setup_hidden, 0);
    bool showSetup = false;
    for(int i = 0; i < 4; i++)
    {
        if(!stepDone[i] && !(hiddenSteps & (1 << i)))
        {
            showSetup = true;
        }
    }
    if(showSetup)
    {
        response.print("<h3>Setup</h3>");
        response.print("<nav class=\"menu\">");
        for(int i = 0; i < 4; i++)
        {
            if(!(hiddenSteps & (1 << i)))
            {
                printSetupStep(&response, stepTitles[i], stepPaths[i], stepDone[i], i);
            }
        }
        response.print("</nav>");
    }
#endif
    response.print("<h3>Status</h3>");
    response.print("<table>");
    printParameter(&response, "Hostname", _hostname.c_str(), "", "hostname");
    printParameter(&response, "MQTT Connected", _network->mqttConnectionState() > 0 ? "Yes" : "No", "", "mqttState");
    if(_nuki != nullptr)
    {
        char lockStateArr[20];
        NukiLock::lockstateToString(_nuki->keyTurnerState().lockState, lockStateArr);
        printParameter(&response, "Nuki Lock paired", _nuki->isPaired() ? ("Yes (BLE Address " + _nuki->getBleAddress().toString() + ")").c_str() : "No", "", "lockPaired");
        printParameter(&response, "Nuki Lock state", lockStateArr, "", "lockState");

        if(_nuki->isPaired())
        {
            const String lockState = pinStateToString((NukiPinState)_preferences->getInt(preference_lock_pin_status, (int)NukiPinState::NotConfigured));
            printParameter(&response, "Nuki Lock PIN status", lockState.c_str(), "", "lockPin");

            if(_preferences->getBool(preference_official_hybrid_enabled, false))
            {
                const String offConnected = _nuki->offConnected() ? "Yes": "No";
                printParameter(&response, "Nuki Lock hybrid mode connected", offConnected.c_str(), "", "lockHybrid");
            }
        }
    }
    if(_nukiOpener != nullptr)
    {
        char openerStateArr[20];
        NukiOpener::lockstateToString(_nukiOpener->keyTurnerState().lockState, openerStateArr);
        printParameter(&response, "Nuki Opener paired", _nukiOpener->isPaired() ? ("Yes (BLE Address " + _nukiOpener->getBleAddress().toString() + ")").c_str() : "No", "", "openerPaired");

        if(_nukiOpener->keyTurnerState().nukiState == NukiOpener::State::ContinuousMode)
        {
            printParameter(&response, "Nuki Opener state", "Open (Continuous Mode)", "", "openerState");
        }
        else
        {
            printParameter(&response, "Nuki Opener state", openerStateArr, "", "openerState");
        }
        if(_nukiOpener->isPaired())
        {
            String openerState = pinStateToString((NukiPinState)_preferences->getInt(preference_opener_pin_status, (int)NukiPinState::NotConfigured));
            printParameter(&response, "Nuki Opener PIN status", openerState.c_str(), "", "openerPin");
        }
    }
    printParameter(&response, "Firmware", NUKI_HUB_VERSION, "/get?page=info", "firmware");
    if(_preferences->getBool(preference_check_updates))
    {
        printParameter(&response, "Latest Firmware", _preferences->getString(preference_latest_version).c_str(), "/get?page=ota", "ota");
    }
    response.print("</table>");

    response.print("<h3>Configuration</h3>");
    response.print("<nav class=\"menu\">");
    buildNavigationMenuEntry(&response, "Network Configuration", "/get?page=ntwconfig");
    buildNavigationMenuEntry(&response, "MQTT Configuration", "/get?page=mqttconfig",  _brokerConfigured ? "" : "Please configure MQTT broker");
    buildNavigationMenuEntry(&response, "Nuki Configuration", "/get?page=nukicfg");
    buildNavigationMenuEntry(&response, "Access Level Configuration", "/get?page=acclvl");
    buildNavigationMenuEntry(&response, "Credentials", "/get?page=cred");
    buildNavigationMenuEntry(&response, "GPIO Configuration", "/get?page=gpiocfg");
    if(_gpio->statusLed().running())
    {
        buildNavigationMenuEntry(&response, "Status LED", "/get?page=ledcfg");
    }
    buildNavigationMenuEntry(&response, "Firmware update", "/get?page=ota");
    buildNavigationMenuEntry(&response, "Import/Export Configuration", "/get?page=impexpcfg");
    if(_preferences->getInt(preference_network_hardware, 0) == 11)
    {
        buildNavigationMenuEntry(&response, "Custom Ethernet Configuration", "/get?page=custntw");
    }
    if (_preferences->getBool(preference_enable_debug_mode, false))
    {
        buildNavigationMenuEntry(&response, "Advanced Configuration", "/get?page=advanced");
    }
    if(_preferences->getBool(preference_webserial_enabled, false) && !lowMemoryMode())
    {
        buildNavigationMenuEntry(&response, "Open Webserial", "/webserial");
    }
#ifndef CONFIG_IDF_TARGET_ESP32H2
    if(_allowRestartToPortal)
    {
        buildNavigationMenuEntry(&response, "Configure Wi-Fi", "/get?page=wifi");
    }
#endif
    buildNavigationMenuEntry(&response, "Info page", "/get?page=info");
    String rebootUrl = "/get?page=reboot&CONFIRMTOKEN=" + _confirmCode;
    buildNavigationMenuEntry(&response, "Reboot Nuki Hub", rebootUrl.c_str());
/*
    String restartServicesUrl = "/get?page=restartservices&CONFIRMTOKEN=" + _confirmCode;
    buildNavigationMenuEntry(&response, "Restart Services", restartServicesUrl.c_str());
*/
    if (_preferences->getInt(preference_http_auth_type, 0) == 2)
    {
        buildNavigationMenuEntry(&response, "Logout", "/get?page=logout");
    }
    response.print("</nav>");
    buildHtmlFooter(&response);
    return response.endSend();
}

void WebCfgServer::printTextarea(PsychicStreamResponse *response,
                                 const char *token,
                                 const char *description,
                                 const char *value,
                                 const size_t& maxLength,
                                 const bool& enabled,
                                 const bool& showLengthRestriction)
{
    char maxLengthStr[20];

    itoa(maxLength, maxLengthStr, 10);

    response->print("<tr><td>");
    response->print(description);
    if(showLengthRestriction)
    {
        response->print(" (Max. ");
        response->print(maxLength);
        response->print(" characters)");
    }
    response->print("</td><td>");
    response->print(" <textarea ");
    if(!enabled)
    {
        response->print("disabled");
    }
    response->print(" name=\"");
    response->print(token);
    response->print("\" maxlength=\"");
    response->print(maxLengthStr);
    response->print("\">");
    response->print(htmlEscape(value));
    response->print("</textarea>");
    response->print("</td></tr>");
}

void WebCfgServer::printDropDown(PsychicStreamResponse *response, const char *token, const char *description, const String preselectedValue, const std::vector<std::pair<String, String>> options, const String className)
{
    response->print("<tr><td>");
    response->print(description);
    response->print("</td><td>");
    if(className.length() > 0)
    {
        response->print("<select class=\"" + className + "\" name=\"");
    }
    else
    {
        response->print("<select name=\"");
    }
    response->print(token);
    response->print("\">");

    for(const auto& option : options)
    {
        if(option.first == preselectedValue)
        {
            response->print("<option selected value=\"");
        }
        else
        {
            response->print("<option value=\"");
        }
        response->print(htmlEscape(option.first.c_str()));
        response->print("\">");
        response->print(htmlEscape(option.second.c_str()));
        response->print("</option>");
    }

    response->print("</select>");
    response->print("</td></tr>");
}

void WebCfgServer::printSetupStep(PsychicStreamResponse *response, const char *title, const char *targetPath, bool done, int index)
{
    response->print("<div class=\"setup-step\"><a href=\"");
    response->print(targetPath);
    response->print("\"><span class=\"state");
    response->print(done ? " done\">Done" : "\">To do");
    response->print("</span>");
    response->print(title);
    response->print("</a>");
    response->print("<form method=\"get\" action=\"/get\" data-confirm=\"Hide this setup step for good? It will not be shown again.\">");
    response->print("<input type=\"hidden\" name=\"page\" value=\"hidestep\"><input type=\"hidden\" name=\"step\" value=\"");
    response->print(index);
    response->print("\"><input type=\"hidden\" name=\"CONFIRMTOKEN\" value=\"");
    response->print(_confirmCode);
    response->print("\"><button type=\"submit\" class=\"dismiss\" title=\"Hide this step\" aria-label=\"Hide this step\">&times;</button></form></div>");
}

void WebCfgServer::buildNavigationMenuEntry(PsychicStreamResponse *response, const char *title, const char *targetPath, const char* warningMessage)
{
    response->print("<a href=\"");
    response->print(targetPath);
    response->print("\">");
    response->print(title);
    if(strcmp(warningMessage, "") != 0)
    {
        response->print("<span>");
        response->print(warningMessage);
        response->print("</span>");
    }
    response->print("</a>");
}

void WebCfgServer::printParameter(PsychicStreamResponse *response, const char *description, const char *value, const char *link, const char *id)
{
    response->print("<tr>");
    response->print("<td>");
    response->print(description);
    response->print("</td>");
    if(strcmp(id, "") == 0)
    {
        response->print("<td>");
    }
    else
    {
        response->print("<td id=\"");
        response->print(id);
        response->print("\">");
    }
    if(strcmp(link, "") == 0)
    {
        response->print(htmlEscape(value));
    }
    else
    {
        response->print("<a href=\"");
        response->print(link);
        response->print("\">");
        response->print(htmlEscape(value));
        response->print("</a>");
    }
    response->print("</td>");
    response->print("</tr>");

}

bool WebCfgServer::isParameterTrue(PsychicRequest* request, const char* key)
{
    if(request->hasParam(key))
    {
        const std::vector<PsychicWebParameter*> parameters = request->getAllParam(key);
        for (PsychicWebParameter* parameter : parameters)
        {
            if(parameter->value() == "1")
            {
                return true;
            }
        }
    }
    return false;
}

#endif

#ifndef NUKI_HUB_UPDATER
bool WebCfgServer::processArgs(PsychicRequest *request, PsychicResponse* resp, String& message)
{
    ProcessArgsState state;

    processMqttArgs(request, state, message);
    processNetworkArgs(request, state, message);
    processCredentialsArgs(request, state, message);
    processNukiArgs(request, state, message);
    processAdvancedArgs(request, state, message);

    if(state.clearSession)
    {
        _sessionProvider->clearSessions();
    }

    if(state.newMFA)
    {
        _preferences->putBool(preference_mfa_reconfigure, true);
    }

    if(state.configChanged)
    {
        message = "Configuration saved, reboot required to apply some settings";
        _rebootRequired = true;
    }
    else if (state.restartServicesReconnect)
    {
        message = "Configuration saved, reboot required to apply some settings";
        _restartServicesRequired = 2;
    }
    else if (state.restartServicesNoReconnect)
    {
        message = "Configuration saved, reboot required to apply some settings";
        _restartServicesRequired = 1;
    }
    else
    {
        message = "Configuration saved.";
    }

    _importExport->readSettings();

    _network->readSettings();

    if(_nuki != nullptr)
    {
        _nuki->readSettings();
    }

    if(_nukiOpener != nullptr)
    {
        _nukiOpener->readSettings();
    }

    return state.configChanged;
}
#endif

#ifndef NUKI_HUB_UPDATER
void WebCfgServer::applySettings(PsychicRequest *request, const Setting* settings, size_t count, ProcessArgsState& state)
{
    for(size_t i = 0; i < count; i++)
    {
        const Setting& setting = settings[i];

        if(!request->hasParam(setting.token))
        {
            continue;
        }

        String value = request->getParam(setting.token)->value();
        bool changed = false;

        switch(setting.type)
        {
        case SettingType::Bool:
        {
            bool v = isParameterTrue(request, setting.token);
            if(setting.needsPsram && lowMemoryMode())
            {
                v = false;
            }
            if(_preferences->getBool(setting.preference, setting.defaultValue != 0) != v)
            {
                _preferences->putBool(setting.preference, v);
                changed = true;
            }
            break;
        }
        case SettingType::Int:
        {
            int v = value.toInt();
            if(setting.isGpio)
            {
                // toInt() turns an empty field and any other text into GPIO 0, an empty field disables the GPIO instead
                value.trim();
                char* end = nullptr;
                v = value.length() == 0 ? -1 : strtol(value.c_str(), &end, 10);
                if(end != nullptr && *end != '\0')
                {
                    Log->printf("Setting %s not changed, \"%s\" is not a GPIO number\n", setting.token, value.c_str());
                    break;
                }
            }
            if((setting.minValue != 0 || setting.maxValue != 0) && (v < setting.minValue || v > setting.maxValue))
            {
                break;
            }
            if(setting.isGpio && v > -1 && !_gpio->isPinAvailable(v))
            {
                Log->printf("Setting %s not changed, GPIO %d is not available on this chip\n", setting.token, v);
                break;
            }
            if(setting.lowMemoryMax > 0 && lowMemoryMode() && v > setting.lowMemoryMax)
            {
                v = setting.lowMemoryMax;
            }
            if(_preferences->getInt(setting.preference, setting.defaultValue) != v)
            {
                _preferences->putInt(setting.preference, v);
                changed = true;
            }
            break;
        }
        case SettingType::String:
            if(_preferences->getString(setting.preference, "") != value)
            {
                _preferences->putString(setting.preference, value);
                changed = true;
            }
            break;
        }

        if(!changed)
        {
            continue;
        }

        Log->print("Setting changed: ");
        Log->println(setting.token);

        switch(setting.effect)
        {
        case SettingEffect::ConfigChanged:
            state.configChanged = true;
            break;
        case SettingEffect::RestartReconnect:
            state.restartServicesReconnect = true;
            break;
        case SettingEffect::RestartNoReconnect:
            state.restartServicesNoReconnect = true;
            break;
        case SettingEffect::ClearSession:
            state.restartServicesNoReconnect = true;
            state.clearSession = true;
            break;
        default:
            break;
        }
    }
}

void WebCfgServer::printSetting(PsychicStreamResponse* response, const Setting* settings, size_t count, const char* token)
{
    for(size_t i = 0; i < count; i++)
    {
        const Setting& setting = settings[i];

        if(strcmp(setting.token, token) != 0)
        {
            continue;
        }

        String label = setting.label;
        if(setting.effect == SettingEffect::ConfigChanged || setting.effect == SettingEffect::RestartReconnect || setting.effect == SettingEffect::RestartNoReconnect)
        {
            label += " <span class=\"tag\">reboot</span>";
        }
        else if(setting.effect == SettingEffect::ClearSession)
        {
            label += " <span class=\"tag\">re-login</span>";
        }

        if(setting.needsPsram && lowMemoryMode())
        {
            label += " <span class=\"tag\">needs PSRAM</span>";
            printDisabledCheckBox(response, label.c_str());
            return;
        }

        if(setting.lowMemoryMax > 0 && lowMemoryMode())
        {
            label += " (max ";
            label += setting.lowMemoryMax;
            label += " without PSRAM)";
        }

        switch(setting.type)
        {
        case SettingType::Bool:
            printCheckBox(response, setting.token, label.c_str(), _preferences->getBool(setting.preference, setting.defaultValue != 0), setting.args);
            break;
        case SettingType::Int:
            printInputField(response, setting.token, label.c_str(), _preferences->getInt(setting.preference, setting.defaultValue), setting.maxLength, setting.args);
            break;
        case SettingType::String:
            printInputField(response, setting.token, label.c_str(), _preferences->getString(setting.preference).c_str(), setting.maxLength, setting.args);
            break;
        }
        return;
    }
}
#endif
