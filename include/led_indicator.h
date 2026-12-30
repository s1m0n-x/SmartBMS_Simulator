#ifndef LED_INDICATOR_H
#define LED_INDICATOR_H

#include <Arduino.h>
#include <Adafruit_NeoPixel.h>

#ifndef LED_PIN
#define LED_PIN 10
#endif
#ifndef LED_COLOR_ORDER
#define LED_COLOR_ORDER NEO_GRB
#endif
#define NUM_LEDS 1

enum LedState {
    LED_STATE_OFF,
    LED_STATE_ADV,        // BLE Advertising (Blue pulsing)
    LED_STATE_CONNECTED,  // BLE Connected (Green steady / breathe)
    LED_STATE_ACTIVITY,   // Short flash for BLE activity (Yellow)
    LED_STATE_ALARM,      // Alarm / Protection active (Red blinking)
    LED_STATE_CLI         // Serial CLI activity (Magenta flash)
};

class LedIndicator {
public:
    LedIndicator();
    void init();
    void update();
    void setState(LedState state);
    void triggerActivity(uint32_t rgb_color = 0xFFFF00, uint32_t duration_ms = 150);

private:
    Adafruit_NeoPixel pixel;
    LedState currentState;
    LedState previousState;
    uint32_t lastAnimTime;
    uint32_t activityEndTime;
    uint32_t activityColor;
    bool isActivityActive;
    uint8_t animPhase;
};

extern LedIndicator statusLed;

#endif // LED_INDICATOR_H
