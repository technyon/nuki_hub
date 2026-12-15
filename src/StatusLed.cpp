#include "StatusLed.h"

#if SOC_RMT_SUPPORTED
#include <algorithm>
#include <cstring>
#include "Arduino.h"
#include "Logger.h"
#include "PreferencesKeys.h"
#include "esp_system.h"
#include "esp_timer.h"

namespace
{
const uint32_t tickMs = 50;
const uint32_t refreshMs = 5000; // repeats the color in case it was disturbed on the way to the LED
const uint32_t connectionDelayMs = 10000; // hides short drops and the time it takes to connect after a restart
const uint32_t ringMs = 5000;
const uint32_t batteryIntervalMs = 5000;
const uint32_t fullScale = 255 * 100; // the highest level at a brightness of 100 %

const uint32_t red = 0xFF0000;
const uint32_t orange = 0xFF6400;
const uint32_t yellow = 0xFFC800;
const uint32_t green = 0x00FF00;
const uint32_t cyan = 0x00FFFF;
const uint32_t blue = 0x0000FF;
const uint32_t purple = 0x8000FF;
const uint32_t white = 0xFFFFFF;

enum class Pattern : uint8_t
{
    Steady,
    Dim,
    Pulse,
    Blink,
    BlinkFast,
    Flash
};

struct Look
{
    uint32_t color;
    Pattern pattern;
};

// One for each StatusLed::State, also listed in the README
const Look looks[] =
{
    { purple, Pattern::Pulse },   // Updating
    { blue, Pattern::Pulse },     // Setup
    { red, Pattern::Blink },      // NoNetwork
    { orange, Pattern::Blink },   // NoMqtt
    { white, Pattern::Pulse },    // NotPaired
    { yellow, Pattern::Steady },  // NotReachable
    { white, Pattern::Flash },    // Ring
    { red, Pattern::BlinkFast },  // Jammed
    { cyan, Pattern::Steady },    // RingToOpen
    { green, Pattern::Pulse },    // Locking
    { orange, Pattern::Pulse },   // Unlocking
    { orange, Pattern::Steady },  // Open
    { orange, Pattern::Dim },     // Unlocked
    { green, Pattern::Dim },      // Locked
    { orange, Pattern::Steady },  // ContinuousMode
    { 0, Pattern::Steady },       // None
};
static_assert(sizeof(looks) / sizeof(looks[0]) == (size_t)StatusLed::State::None + 1, "one look for each state");

uint8_t patternLevel(Pattern pattern, uint32_t ms)
{
    switch(pattern)
    {
    case Pattern::Dim:
        return 51;
    case Pattern::Pulse:
    {
        // Squared, because the eye sees a low level brighter than it is
        const uint32_t phase = ms % 3000;
        const uint32_t ramp = phase < 1500 ? phase : 3000 - phase;
        return 10 + 245 * ramp * ramp / (1500 * 1500);
    }
    case Pattern::Blink:
        return ms % 2000 < 1000 ? 255 : 0;
    case Pattern::BlinkFast:
        return ms % 500 < 250 ? 255 : 0;
    case Pattern::Flash:
        return ms % 500 < 150 ? 255 : 0;
    default:
        return 255;
    }
}

// True once something applies for longer than connectionDelayMs
bool lasts(bool applies, uint32_t& since, uint32_t now)
{
    if(!applies)
    {
        since = now;
    }
    return now - since >= connectionDelayMs;
}
}

StatusLed* StatusLed::_inst = nullptr;

void StatusLed::begin(uint8_t pin, Preferences* preferences, bool showColors)
{
    if(_running)
    {
        return;
    }

    _preferences = preferences;
    readSettings();
    if(showColors)
    {
        checkColors(_rgbOrder.load());
    }

    rmt_tx_channel_config_t channelConfig = {};
    channelConfig.gpio_num = (gpio_num_t)pin;
    channelConfig.clk_src = RMT_CLK_SRC_DEFAULT;
    channelConfig.resolution_hz = 10000000;
    channelConfig.mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL;
    channelConfig.trans_queue_depth = 4;

    // A bit is high for 0.4 us and low for 0.8 us, or the other way round for a 1
    rmt_bytes_encoder_config_t encoderConfig = {};
    encoderConfig.bit0.level0 = 1;
    encoderConfig.bit0.duration0 = 4;
    encoderConfig.bit0.duration1 = 8;
    encoderConfig.bit1.level0 = 1;
    encoderConfig.bit1.duration0 = 8;
    encoderConfig.bit1.duration1 = 4;
    encoderConfig.flags.msb_first = 1;

    _lastDrawn = millis() - refreshMs; // the LED may still show a color from before the restart
    _mutex = xSemaphoreCreateMutex();

    // Not a FreeRTOS timer: its task would take 2.5 KB of RAM on the ESP32, also without an LED
    esp_timer_create_args_t timerConfig = {};
    timerConfig.callback = onTimer;
    timerConfig.arg = this;
    timerConfig.name = "statusLed";
    esp_timer_handle_t timer = nullptr;

    if(_mutex == nullptr ||
            rmt_new_tx_channel(&channelConfig, &_channel) != ESP_OK ||
            rmt_new_bytes_encoder(&encoderConfig, &_encoder) != ESP_OK ||
            rmt_enable(_channel) != ESP_OK ||
            esp_timer_create(&timerConfig, &timer) != ESP_OK ||
            esp_timer_start_periodic(timer, tickMs * 1000) != ESP_OK)
    {
        Log->printf("Status LED on GPIO %d could not be started\n", pin);
        return;
    }

    _running = true;
    _inst = this;
    esp_register_shutdown_handler(onShutdown);
}

bool StatusLed::running() const
{
    return _running;
}

void StatusLed::readSettings()
{
    _brightness.store(std::clamp<int>(_preferences->getInt(preference_status_led_brightness, 10), 1, 100));
    _rgbOrder.store(_preferences->getInt(preference_status_led_order, 0) == 1);
    _showDeviceState.store(_preferences->getBool(preference_status_led_device_state, false));
}

void StatusLed::checkColors(bool rgbOrder)
{
    _checkRgbOrder.store(rgbOrder);
    _checkRequested.store(true);
}

void StatusLed::setUpdating()
{
    _updating.store(true);
}

void StatusLed::reportNetwork(bool accessPointOpen, bool networkConnected, bool mqttConnected)
{
    _accessPointOpen.store(accessPointOpen);
    _mqttConnected.store(mqttConnected);
    _networkConnected.store(networkConnected);
}

void StatusLed::reportPaired(Device device, bool paired)
{
    _notPaired[(uint8_t)device].store(!paired);
}

void StatusLed::reportUnreachable(Device device)
{
    _unreachable[(uint8_t)device].store(true);
}

void StatusLed::reportState(Device device, State state, bool batteryCritical)
{
    _deviceState[(uint8_t)device].store(state);
    _batteryCritical[(uint8_t)device].store(batteryCritical);
    _unreachable[(uint8_t)device].store(false);
}

void StatusLed::reportRing()
{
    _ring.store(true);
}

void StatusLed::onTimer(void* led)
{
    static_cast<StatusLed*>(led)->render();
}

// Runs in the timer task, which must not wait
void StatusLed::render()
{
    if(xSemaphoreTake(_mutex, 0) != pdTRUE)
    {
        return;
    }

    const uint32_t now = millis();
    const State state = currentState(now);
    if(state != _state)
    {
        _state = state;
        _stateStart = now;
    }

    uint32_t color = looks[(uint8_t)state].color;
    uint8_t level = patternLevel(looks[(uint8_t)state].pattern, now - _stateStart);
    bool rgbOrder = _rgbOrder.load();

    // A short red flash on top of the device state or the dark LED. A battery can be critical for weeks, so it doesn't replace them.
    const uint32_t batteryPhase = now % batteryIntervalMs;
    if(state > State::NotReachable && batteryPhase < 400 && (_batteryCritical[0].load() || _batteryCritical[1].load()))
    {
        color = red;
        level = batteryPhase >= 100 && batteryPhase < 300 ? 255 : 0;
    }

    if(_checkRequested.exchange(false))
    {
        _checking = true;
        _checkStart = now;
    }
    const uint32_t checkSeconds = (now - _checkStart) / 1000;
    _checking = _checking && checkSeconds < 3;
    if(_checking)
    {
        color = red >> (8 * checkSeconds);
        level = 255;
        rgbOrder = _checkRgbOrder.load();
    }

    const bool refresh = now - _lastDrawn >= refreshMs;
    if(refresh)
    {
        _lastDrawn = now;
    }
    draw(color, level, rgbOrder, refresh);
    xSemaphoreGive(_mutex);
}

StatusLed::State StatusLed::currentState(uint32_t now)
{
    const bool networkConnected = _networkConnected.load();
    const bool noNetwork = lasts(!networkConnected, _noNetworkSince, now);
    const bool noMqtt = lasts(networkConnected && !_mqttConnected.load(), _noMqttSince, now);
    const bool unreachable = lasts(_unreachable[0].load() || _unreachable[1].load(), _unreachableSince, now);

    if(_ring.exchange(false))
    {
        _ringing = true;
        _ringStart = now;
    }
    _ringing = _ringing && now - _ringStart < ringMs;

    if(_updating.load())
    {
        return State::Updating;
    }
    if(_accessPointOpen.load())
    {
        return State::Setup;
    }
    if(noNetwork)
    {
        return State::NoNetwork;
    }
    if(noMqtt)
    {
        return State::NoMqtt;
    }
    if(_notPaired[0].load() || _notPaired[1].load())
    {
        return State::NotPaired;
    }
    if(unreachable)
    {
        return State::NotReachable;
    }
    if(!_showDeviceState.load())
    {
        return State::None;
    }
    if(_ringing)
    {
        return State::Ring;
    }
    return std::min(_deviceState[0].load(), _deviceState[1].load());
}

void StatusLed::draw(uint32_t color, uint8_t level, bool rgbOrder, bool refresh)
{
    const uint8_t channels[3] = { (uint8_t)(color >> 16), (uint8_t)(color >> 8), (uint8_t)color };
    uint32_t scale = level * _brightness.load();

    // At least 1 for the weakest channel, or a dim orange would turn red
    for(const uint32_t channel : channels)
    {
        if(scale > 0 && channel > 0)
        {
            scale = std::max(scale, (fullScale + channel - 1) / channel);
        }
    }

    uint8_t frame[3];
    for(int i = 0; i < 3; i++)
    {
        frame[i] = channels[i] * scale / fullScale;
    }
    if(!rgbOrder)
    {
        std::swap(frame[0], frame[1]);
    }

    if(!refresh && memcmp(frame, _frame, sizeof(frame)) == 0)
    {
        return;
    }
    memcpy(_frame, frame, sizeof(frame));

    rmt_transmit_config_t config = {};
    config.flags.queue_nonblocking = 1;
    rmt_transmit(_channel, _encoder, _frame, sizeof(_frame), &config);
}

// The LED keeps its last color without a signal, so it is turned off before a restart. During an update it stays purple, the updater doesn't drive it.
void StatusLed::onShutdown()
{
    // Not given back, so the timer doesn't draw anymore
    if(xSemaphoreTake(_inst->_mutex, pdMS_TO_TICKS(100)) != pdTRUE)
    {
        return;
    }
    // The LED takes a color once the line was low for 0.3 ms
    delay(2);
    _inst->draw(_inst->_updating.load() ? purple : 0, 255, _inst->_rgbOrder.load(), true);
    delay(2);
}
#endif
