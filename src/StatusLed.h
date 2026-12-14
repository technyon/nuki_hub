#pragma once

#include <atomic>
#include <cstdint>
#include <Preferences.h>
#include "soc/soc_caps.h"
#if SOC_RMT_SUPPORTED
#include "driver/rmt_tx.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#endif

// Shows the state of Nuki Hub on a WS2812 RGB LED and, if enabled, the state of the lock and opener.
// The report functions only store what they are told. A timer draws the LED, so it keeps moving while a task waits for Bluetooth or the network.
class StatusLed
{
public:
    enum class Device : uint8_t
    {
        Lock,
        Opener
    };

    // In order of priority: the first state that applies is shown
    enum class State : uint8_t
    {
        Updating,
        Setup,
        NoNetwork,
        NoMqtt,
        NotPaired,
        NotReachable,
        // Reported by the lock and opener, shown if "Show device state" is enabled
        Ring,
        Jammed,
        RingToOpen,
        Locking,
        Unlocking,
        Open,
        Unlocked,
        Locked,
        ContinuousMode,
        None
    };

#if SOC_RMT_SUPPORTED
    void begin(uint8_t pin, Preferences* preferences, bool showColors);
    bool running() const;
    void readSettings();
    void checkColors(bool rgbOrder); // red, green and blue for a second each

    void setUpdating();
    void reportNetwork(bool accessPointOpen, bool networkConnected, bool mqttConnected);
    void reportPaired(Device device, bool paired);
    void reportUnreachable(Device device);
    void reportState(Device device, State state, bool batteryCritical);
    void reportRing();

private:
    static void onTimer(void* led);
    static void onShutdown();
    void render();
    State currentState(uint32_t now);
    void draw(uint32_t color, uint8_t level, bool rgbOrder, bool refresh);

    static StatusLed* _inst;

    Preferences* _preferences = nullptr;
    bool _running = false;
    rmt_channel_handle_t _channel = nullptr;
    rmt_encoder_handle_t _encoder = nullptr;
    SemaphoreHandle_t _mutex = nullptr;

    std::atomic<uint8_t> _brightness{10};
    std::atomic<bool> _rgbOrder{false};
    std::atomic<bool> _showDeviceState{false};
    std::atomic<bool> _checkRequested{false};
    std::atomic<bool> _checkRgbOrder{false};

    std::atomic<bool> _updating{false};
    std::atomic<bool> _accessPointOpen{false};
    std::atomic<bool> _networkConnected{false};
    std::atomic<bool> _mqttConnected{false};
    std::atomic<bool> _ring{false};
    std::atomic<bool> _notPaired[2] = { {false}, {false} };
    std::atomic<bool> _unreachable[2] = { {false}, {false} };
    std::atomic<bool> _batteryCritical[2] = { {false}, {false} };
    std::atomic<State> _deviceState[2] = { {State::None}, {State::None} };

    // Only used by the timer
    State _state = State::None;
    uint32_t _stateStart = 0;
    uint32_t _noNetworkSince = 0;
    uint32_t _noMqttSince = 0;
    uint32_t _unreachableSince = 0;
    uint32_t _ringStart = 0;
    bool _ringing = false;
    uint32_t _checkStart = 0;
    bool _checking = false;
    uint32_t _lastDrawn = 0;
    uint8_t _frame[3] = {};
#else
    // The ESP32-C61 has no RMT peripheral, which drives the LED on the other chips
    bool running() const { return false; }
    void readSettings() {}
    void checkColors(bool) {}
    void setUpdating() {}
    void reportNetwork(bool, bool, bool) {}
    void reportPaired(Device, bool) {}
    void reportUnreachable(Device) {}
    void reportState(Device, State, bool) {}
    void reportRing() {}
#endif
};
