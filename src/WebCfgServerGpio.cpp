#include "WebCfgServer.h"
#include "WebCfgServerConstants.h"
#include "PreferencesKeys.h"
#include "Logger.h"
#include "RestartReason.h"

#ifndef NUKI_HUB_UPDATER
static const Setting statusLedSettings[] =
{
    {"LEDBRIGHT", "Brightness in % (min 1, max 100)", preference_status_led_brightness, SettingType::Int, 10, 1, 100, 3, "", SettingEffect::None},
    {"LEDORDER", "Color order", preference_status_led_order, SettingType::Int, 0, 0, 1, 1, "", SettingEffect::None},
    {"LEDDEVICE", "Show device state (lock and opener)", preference_status_led_device_state, SettingType::Bool, 0, 0, 0, 0, "", SettingEffect::None},
};

static const size_t statusLedSettingsCount = sizeof(statusLedSettings) / sizeof(statusLedSettings[0]);

esp_err_t WebCfgServer::buildGpioConfigHtml(PsychicRequest *request, PsychicResponse* resp)
{
    PsychicStreamResponse response(resp, "text/html");
    response.beginSend();
    buildHtmlHeader(&response);
    response.print("<form method=\"post\" action=\"post\">");
    response.print("<input type=\"hidden\" name=\"page\" value=\"savegpiocfg\">");
    response.print("<h3>GPIO Configuration</h3>");
    response.print("<table>");
    printCheckBox(&response, "RETGPIO", "Retain Input GPIO MQTT state", _preferences->getBool(preference_retain_gpio, false), "");

    const auto& availablePins = _gpio->availablePins();
    const auto& disabledPins = _gpio->getDisabledPins();

    for(const auto& pin : availablePins)
    {
        String pinStr = String(pin);
        String label = "Gpio " + pinStr;
#if SOC_RMT_SUPPORTED && defined(PIN_RGB_LED)
        if(pin == PIN_RGB_LED)
        {
            label += " (RGB LED on many dev boards)";
        }
#endif
        bool disabled = std::find(disabledPins.begin(), disabledPins.end(), pin) != disabledPins.end();
        response.print("<tr><td>" + label + "</td><td><select class=\"gpioselect\" name=\"" + pinStr + "\" data-value=\"" + (disabled ? String("21") : getPreselectionForGpio(pin)) + "\"></select></td></tr>");
    }

    response.print("</table>");
    response.print("<div class=\"actions\"><input type=\"submit\" name=\"submit\" value=\"Save\"></div>");
    response.print("</form>");

    response.print("<template id=\"gpiooptions\">");

    for(const auto& option : getGpioOptions())
    {
        response.print("<option value=\"");
        response.print(htmlEscape(option.first.c_str()));
        response.print("\">");
        response.print(htmlEscape(option.second.c_str()));
        response.print("</option>");
    }

    response.print("</template>");
    buildHtmlFooter(&response);
    return response.endSend();
}

void WebCfgServer::processGpioArgs(PsychicRequest *request, PsychicResponse* resp)
{
    std::vector<PinEntry> pinConfiguration;

    if(request->hasParam("RETGPIO"))
    {
        // The checkbox posts a hidden "0" before the checked "1"
        const bool retain = isParameterTrue(request, "RETGPIO");

        if(_preferences->getBool(preference_retain_gpio, false) != retain)
        {
            _preferences->putBool(preference_retain_gpio, retain);
        }
    }

    for (int i=0; i < 100; i++)
    {
        String gpio = String(i);
        if (!request->hasParam(gpio.c_str())) continue;
        const PsychicWebParameter* p = request->getParam(gpio.c_str());

        PinRole role = (PinRole)p->value().toInt();
        if(role != PinRole::Disabled)
        {
            PinEntry entry;
            entry.pin = p->name().toInt();
            entry.role = role;
            pinConfiguration.push_back(entry);
        }
    }

    _gpio->savePinConfiguration(pinConfiguration);
}

esp_err_t WebCfgServer::buildStatusLedConfigHtml(PsychicRequest *request, PsychicResponse* resp)
{
    PsychicStreamResponse response(resp, "text/html");
    response.beginSend();
    buildHtmlHeader(&response);
    response.print("<form method=\"post\" action=\"post\">");
    response.print("<input type=\"hidden\" name=\"page\" value=\"saveledcfg\">");
    response.print("<h3>Status LED</h3>");
    response.print("<table>");
    printSetting(&response, statusLedSettings, statusLedSettingsCount, "LEDBRIGHT");
    printDropDown(&response, "LEDORDER", "Color order", String(_preferences->getInt(preference_status_led_order, 0)), { { "0", "GRB (most boards)" }, { "1", "RGB" } }, "");
    response.print("<tr><td>Shows red, green and blue if the color order is right</td><td><button type=\"button\" data-led-check>Check colors</button></td></tr>");
    printSetting(&response, statusLedSettings, statusLedSettingsCount, "LEDDEVICE");
    response.print("</table>");
    response.print("<p><a href=\"https://github.com/technyon/nuki_hub#status-led-ws2812-optional\" target=\"_blank\">What the colors mean</a></p>");
    response.print("<div class=\"actions\"><input type=\"submit\" name=\"submit\" value=\"Save\"></div>");
    response.print("</form>");
    buildHtmlFooter(&response);
    return response.endSend();
}

void WebCfgServer::processStatusLedArgs(PsychicRequest *request)
{
    ProcessArgsState state;
    applySettings(request, statusLedSettings, statusLedSettingsCount, state);
    _gpio->statusLed().readSettings();
}

const std::vector<std::pair<String, String>> WebCfgServer::getGpioOptions() const
{
    std::vector<std::pair<String, String>> options;

    const auto& roles = _gpio->getAllRoles();

    for(const auto& role : roles)
    {
        options.push_back( std::make_pair(String((int)role), _gpio->getRoleDescription(role)));
    }

    return options;
}

const String WebCfgServer::getPreselectionForGpio(const uint8_t &pin) const
{
    const std::vector<PinEntry>& pinConfiguration = _gpio->pinConfiguration();

    for(const auto& entry : pinConfiguration)
    {
        if(pin == entry.pin)
        {
            return String((int8_t)entry.role);
        }
    }

    return String((int8_t)PinRole::Disabled);
}

#endif
