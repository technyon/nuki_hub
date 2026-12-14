#pragma once

#include <cstdint>
#include <functional>
#include <Preferences.h>
#include <vector>
#include "soc/soc_caps.h"
#include "StatusLed.h"

class String;

enum class PinRole
{
    Disabled,
    InputLock,
    InputUnlock,
    InputUnlatch,
    InputLockNgo,
    InputLockNgoUnlatch,
    InputElectricStrikeActuation,
    InputActivateRTO,
    InputActivateCM,
    InputDeactivateRtoCm,
    InputDeactivateRTO,
    InputDeactivateCM,
    OutputHighLocked,
    OutputHighUnlocked,
    OutputHighMotorBlocked,
    OutputHighRtoActive,
    OutputHighCmActive,
    OutputHighRtoOrCmActive,
    GeneralOutput,
    GeneralInputPullDown,
    GeneralInputPullUp,
    Ethernet,
    OutputHighMqttConnected,
    OutputHighNetworkConnected,
    OutputHighBluetoothCommError,
    OutputHighBluetoothComm,
    DoorSensorDoorOpenOnConnected,
    DoorSensorDoorClosedOnConnected,
    OutputHighDoorOpen,
    OutputHighDoorClosed,
    OutputWs2812StatusLed,
};

enum class GpioAction
{
    Lock,
    Unlock,
    Unlatch,
    LockNgo,
    LockNgoUnlatch,
    ElectricStrikeActuation,
    ActivateRTO,
    ActivateCM,
    DeactivateRtoCm,
    DeactivateRTO,
    DeactivateCM,
    GeneralInput,
    DoorSensorOpen,
    DoorSensorClosed,
    None
};

struct PinEntry
{
    uint8_t pin = 0;
    PinRole role = PinRole::Disabled;
};

class Gpio
{
public:
    Gpio(Preferences* preferences);
    static void init();

    void addCallback(std::function<void(const GpioAction&, const int&)> callback);

    void loadPinConfiguration();
    void savePinConfiguration(const std::vector<PinEntry>& pinConfiguration);

    const std::vector<uint8_t>& availablePins() const;
    bool isPinAvailable(int pin) const;
    const std::vector<PinEntry>& pinConfiguration() const;
    const std::vector<int> getDisabledPins() const;
    const PinRole getPinRole(const int& pin) const;
    const std::vector<uint8_t> getPinsWithRole(PinRole role) const;

    String getRoleDescription(const PinRole& role) const;

    void getConfigurationText(String& text, const std::vector<PinEntry>& pinConfiguration, const String& linebreak = "\n") const;

    const std::vector<PinRole>& getAllRoles() const;

    void setPinOutput(const uint8_t& pin, const uint8_t& state);
    void setPinOutput(const std::vector<uint8_t>& pins, const uint8_t& state);
    void setPins();

    StatusLed& statusLed();

private:
    void IRAM_ATTR notify(const GpioAction& action, const int& pin);
    void IRAM_ATTR onTimer();
    bool IRAM_ATTR isTriggered(const PinEntry& pinEntry);
    GpioAction IRAM_ATTR getGpioAction(const PinEntry& entry) const;
    static void IRAM_ATTR isrOnTimer();

#if defined(CONFIG_IDF_TARGET_ESP32C3)
    //Based on https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-reference/peripherals/gpio.html and https://www.espressif.com/sites/default/files/documentation/esp32-c3_datasheet_en.pdf
    const std::vector<uint8_t> _availablePins = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 18, 19, 20, 21 };
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
    //Based on https://github.com/atomic14/esp32-s3-pinouts?tab=readme-ov-file and https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/gpio.html and https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf
    const std::vector<uint8_t> _availablePins = { 1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 21,
#if !defined(CONFIG_SPIRAM)
        35, // used by octal PSRAM
#endif
        38, 39, 40, 41, 42, 47, 48 };
#elif defined(CONFIG_IDF_TARGET_ESP32S31)
    //Based on https://docs.espressif.com/projects/esp-idf/en/latest/esp32s31/api-reference/peripherals/gpio.html and https://documentation.espressif.com/esp32-s31_datasheet_en.pdf
    const std::vector<uint8_t> _availablePins = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 35, 38, 39, 40, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 60 };
#elif defined(CONFIG_IDF_TARGET_ESP32C5)
    //Based on https://docs.espressif.com/projects/esp-idf/en/latest/esp32c5/api-reference/peripherals/gpio.html and https://www.espressif.com/sites/default/files/documentation/esp32-c5_datasheet_en.pdf
    //GPIO 15 is the PSRAM chip select and is removed in the constructor when the PSRAM runs.
    std::vector<uint8_t> _availablePins = { 0, 1, 3, 4, 5, 6, 8, 9, 10, 11, 12, 15, 23, 24, 26, 27 };
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
    //Based on https://docs.espressif.com/projects/esp-idf/en/latest/esp32c6/api-reference/peripherals/gpio.html and https://www.espressif.com/sites/default/files/documentation/esp32-c6_datasheet_en.pdf
    const std::vector<uint8_t> _availablePins = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23 };
#elif defined(CONFIG_IDF_TARGET_ESP32C61)
    //Based on https://docs.espressif.com/projects/esp-idf/en/latest/esp32c61/api-reference/peripherals/gpio.html and https://www.espressif.com/sites/default/files/documentation/esp32-c61_datasheet_en.pdf
    const std::vector<uint8_t> _availablePins = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 22, 23, 24, 25, 26, 27, 28, 29 };
#elif defined(CONFIG_IDF_TARGET_ESP32P4)
    //Based on https://docs.espressif.com/projects/esp-idf/en/latest/esp32p4/api-reference/peripherals/gpio.html
    const std::vector<uint8_t> _availablePins = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33 };
#elif defined(CONFIG_IDF_TARGET_ESP32H2)
    //Based on https://docs.espressif.com/projects/esp-idf/en/latest/esp32h2/api-reference/peripherals/gpio.html and https://www.espressif.com/sites/default/files/documentation/esp32-h2_datasheet_en.pdf
    const std::vector<uint8_t> _availablePins = { 0, 1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 13, 14, 22, 23, 24, 25, 26, 27 };
#else
    //Based on https://randomnerdtutorials.com/esp32-pinout-reference-gpios/
    //The ESP32 has no GPIO 24. GPIO 20 is only led out on ESP32-PICO-V3 packages and added in the constructor there.
    //GPIO 16 and 17 are removed in the constructor when the PSRAM runs on them.
    std::vector<uint8_t> _availablePins = { 2, 4, 5, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33 };
#endif
    const std::vector<PinRole> _allRoles =
    {
        PinRole::Disabled,
        PinRole::InputLock,
        PinRole::InputUnlock,
        PinRole::InputUnlatch,
        PinRole::InputLockNgo,
        PinRole::InputLockNgoUnlatch,
        PinRole::InputElectricStrikeActuation,
        PinRole::InputActivateRTO,
        PinRole::InputActivateCM,
        PinRole::InputDeactivateRtoCm,
        PinRole::InputDeactivateRTO,
        PinRole::InputDeactivateCM,
        PinRole::OutputHighMqttConnected,
        PinRole::OutputHighNetworkConnected,
        PinRole::OutputHighBluetoothComm,
        PinRole::OutputHighBluetoothCommError,
#if SOC_RMT_SUPPORTED
        PinRole::OutputWs2812StatusLed,
#endif
        PinRole::OutputHighLocked,
        PinRole::OutputHighUnlocked,
        PinRole::OutputHighMotorBlocked,
        PinRole::OutputHighRtoActive,
        PinRole::OutputHighCmActive,
        PinRole::OutputHighRtoOrCmActive,
        PinRole::GeneralInputPullDown,
        PinRole::GeneralInputPullUp,
        PinRole::GeneralOutput,
        PinRole::Ethernet,
        PinRole::DoorSensorDoorOpenOnConnected,
        PinRole::DoorSensorDoorClosedOnConnected,
        PinRole::OutputHighDoorOpen,
        PinRole::OutputHighDoorClosed,
    };

    std::vector<PinEntry> _pinConfiguration;

    std::vector<std::function<void(const GpioAction&, const int&)>> _callbacks;

    static Gpio* _inst;

    uint8_t _triggerState[SOC_GPIO_PIN_COUNT] = {};
    hw_timer_t* timer = nullptr;

    bool _first = true;

    Preferences* _preferences = nullptr;

    StatusLed _statusLed;
};
