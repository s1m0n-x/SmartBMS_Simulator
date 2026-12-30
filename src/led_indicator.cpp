#include "led_indicator.h"

LedIndicator statusLed;

LedIndicator::LedIndicator()
    : pixel(NUM_LEDS, -1, LED_COLOR_ORDER + NEO_KHZ800),
      currentState(LED_STATE_OFF),
      previousState(LED_STATE_OFF),
      lastAnimTime(0),
      activityEndTime(0),
      activityColor(0),
      isActivityActive(false),
      animPhase(0) {}

void LedIndicator::init() {
    pixel.setPin(LED_PIN);
    pixel.begin();
    pixel.setBrightness(40);
    pixel.clear();
    pixel.show();
    setState(LED_STATE_ADV);
}

void LedIndicator::setState(LedState state) {
    if (currentState != state) {
        previousState = currentState;
        currentState = state;
    }
}

void LedIndicator::triggerActivity(uint32_t rgb_color, uint32_t duration_ms) {
    activityColor = rgb_color;
    activityEndTime = millis() + duration_ms;
    isActivityActive = true;
    pixel.setPixelColor(0, activityColor);
    pixel.show();
}

void LedIndicator::update() {
    uint32_t now = millis();

    // Check if temporary activity flash is running
    if (isActivityActive) {
        if (now >= activityEndTime) {
            isActivityActive = false;
        } else {
            return; // Maintain activity flash
        }
    }

    if (now - lastAnimTime < 40) {
        return; // ~25 FPS animation loop
    }
    lastAnimTime = now;
    animPhase += 4;

    switch (currentState) {
        case LED_STATE_OFF:
            pixel.setPixelColor(0, 0);
            break;

        case LED_STATE_ADV: { // Blue pulse / breathing (integer triangle wave, zero FPU overhead)
            uint16_t tri = (animPhase < 128) ? (animPhase * 2U) : ((255U - animPhase) * 2U);
            uint8_t brightness = (uint8_t)((tri * 160U) / 255U);
            pixel.setPixelColor(0, pixel.Color(0, 0, brightness));
            break;
        }

        case LED_STATE_CONNECTED: { // Green gentle breathe (integer triangle wave)
            uint16_t tri = (animPhase < 128) ? (animPhase * 2U) : ((255U - animPhase) * 2U);
            uint8_t brightness = (uint8_t)(20U + (tri * 120U) / 255U);
            pixel.setPixelColor(0, pixel.Color(0, brightness, 0));
            break;
        }

        case LED_STATE_ACTIVITY: // Yellow
            pixel.setPixelColor(0, pixel.Color(128, 128, 0));
            break;

        case LED_STATE_ALARM: { // Fast Red blink
            bool on = (now / 200) % 2 == 0;
            pixel.setPixelColor(0, on ? pixel.Color(200, 0, 0) : pixel.Color(0, 0, 0));
            break;
        }

        case LED_STATE_CLI: // Magenta
            pixel.setPixelColor(0, pixel.Color(150, 0, 150));
            break;
    }

    pixel.show();
}
