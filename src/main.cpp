#include <Arduino.h>
#include <nvs_flash.h>
#include <esp_mac.h>
#include "mode_manager.h"
#include "led_indicator.h"

#include "jbd_bms_simulator.h"
#include "jbd_ble_server.h"
#include "jbd_serial_cli.h"

#include "ant_bms_simulator.h"
#include "ant_ble_server.h"
#include "ant_serial_cli.h"

#include "jk_bms_simulator.h"
#include "jk_ble_bms_server.h"
#include "jk_serial_cli.h"

#include "daly_bms_simulator.h"
#include "daly_ble_server.h"
#include "daly_serial_cli.h"

#include "mitm_sniffer.h"

static AppMode s_boot_mode = AppMode::JBD;
static uint32_t s_last_tick_ms = 0;
static uint32_t s_sim_accum_ms = 0;
static constexpr int BOOT_BTN_PIN = 9; // Onboard BOOT button on ESP32-C3-Zero
static uint32_t s_boot_btn_low_since = 0;
static bool s_boot_btn_handled = false;

void setup() {
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxBufferSize(2048);
    Serial.setRxBufferSize(512);
#endif
    Serial.begin(115200);
    uint32_t t0 = millis();
    while (!Serial && (millis() - t0 < 1200)) {
        delay(10);
    }

    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    s_boot_mode = mode_load_from_nvs();
    mode_set_active(s_boot_mode);
    mode_apply_ble_mac(s_boot_mode);

    statusLed.init();
    pinMode(BOOT_BTN_PIN, INPUT_PULLUP);

    uint8_t bt_mac[6] = {0};
    esp_read_mac(bt_mac, ESP_MAC_BT);

    Serial.println("\n========================================================");
    Serial.printf("  SmartBMS 5-in-1 All-in-One | Active Mode: %-4s\n", mode_to_name(s_boot_mode));
    Serial.printf("  BLE MAC: %02X:%02X:%02X:%02X:%02X:%02X | LED GPIO: %d\n",
                  bt_mac[0], bt_mac[1], bt_mac[2], bt_mac[3], bt_mac[4], bt_mac[5], LED_PIN);
    Serial.println("  Switch anytime: mode <jbd|ant|jk|daly|mitm>");
    Serial.println("========================================================");

    // Lazy-allocate ONLY the active mode's simulator, BLE server & CLI
    switch (s_boot_mode) {
        case AppMode::JBD:
            g_jbdBmsSim = new JbdBMSSimulator();
            g_jbdBleServer = new JbdBleServer();
            jbdBmsSim.init();
            jbdBleServer.setup();
            jbd_cli_setup();
            statusLed.triggerActivity(0x00FF00, 400);
            break;

        case AppMode::ANT:
            g_antBmsSim = new AntBMSSimulator();
            g_antBleServer = new AntBLEServer();
            g_antCli = new AntSerialCLI();
            antBmsSim.init();
            antBleServer.init();
            antCli.init();
            statusLed.triggerActivity(0x00FF00, 400);
            break;

        case AppMode::JK:
            g_bmsSim = new JKBMSSimulator();
            g_bleBmsServer = new BLEBMSServer();
            g_serialCli = new SerialCLI();
            bmsSim.init();
            bleBmsServer.init("jK-vBMS");
            serialCli.init();
            statusLed.triggerActivity(0x00FF00, 400);
            break;

        case AppMode::DALY:
            g_dalyBmsSim = new DalyBMSSimulator();
            g_dalyBleServer = new DalyBLEServer();
            g_dalyCli = new DalySerialCLI();
            dalyBmsSim.init();
            dalyBleServer.init();
            dalyCli.init();
            statusLed.triggerActivity(0x00FF00, 400);
            break;

        case AppMode::MITM:
            g_mitmSniffer = new MitmSniffer();
            mitmSniffer.init();
            statusLed.triggerActivity(0x0000FF, 400);
            break;
    }

    s_last_tick_ms = millis();
}

void loop() {
    uint32_t now = millis();
    uint32_t delta_ms = now - s_last_tick_ms;
    s_last_tick_ms = now;
    s_sim_accum_ms += delta_ms;
    bool sim_tick = (s_sim_accum_ms >= 100);

    switch (s_boot_mode) {
        case AppMode::JBD:
            if (sim_tick) {
                jbdBmsSim.update(s_sim_accum_ms);
            }
            jbd_cli_loop();
            break;

        case AppMode::ANT:
            antCli.update();
            if (sim_tick) {
                antBmsSim.update(s_sim_accum_ms);
            }
            antBleServer.update(delta_ms);
            break;

        case AppMode::JK:
            if (sim_tick) {
                bmsSim.update(s_sim_accum_ms);
            }
            bleBmsServer.update();
            serialCli.update();
            break;

        case AppMode::DALY:
            dalyCli.update();
            if (sim_tick) {
                dalyBmsSim.update(s_sim_accum_ms);
            }
            dalyBleServer.update(delta_ms);
            break;

        case AppMode::MITM:
            mitmSniffer.update(delta_ms);
            break;
    }

    if (sim_tick) {
        s_sim_accum_ms = 0;
    }

    // Hardware fallback: pressing onboard BOOT button (GPIO 9) exits API mode back to human console
    if (digitalRead(BOOT_BTN_PIN) == LOW) {
        if (s_boot_btn_low_since == 0) {
            s_boot_btn_low_since = now ? now : 1;
        } else if (!s_boot_btn_handled && (now - s_boot_btn_low_since >= 45)) {
            s_boot_btn_handled = true;
            if (g_api_mode) {
                mode_set_api_mode(false, false);
                statusLed.triggerActivity(0x00FF80, 350);
                Serial.println("\n[API] Exited API mode via BOOT button (GPIO 9).");
            }
        }
    } else {
        s_boot_btn_low_since = 0;
        s_boot_btn_handled = false;
    }

    statusLed.update();
    delay(10);
}
