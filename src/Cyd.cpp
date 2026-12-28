#include <Arduino.h>
#include <Wire.h>
#include "Cyd.h"
#include "config.h"

LGFX_Device display;

static lgfx::Bus_SPI       bus;
static lgfx::Panel_ST7789  st7789;
static lgfx::Panel_ILI9341 ili9341;

static bool capacitive = false;

constexpr int     PIN_TFT_CS      = 15;
constexpr int     PIN_XPT_CS      = 33;  // resistive touch chip
constexpr int     PIN_XPT_IRQ     = 36;  // low while the screen is pressed
constexpr int     PIN_CST_SDA     = 33;  // capacitive touch chip
constexpr int     PIN_CST_SCL     = 32;
constexpr int     PIN_CST_RST     = 25;
constexpr uint8_t CST_ADDR        = 0x15;
constexpr int     SPEAKER_CHANNEL = 2;

// CYDs come with either display controller. Register 0xDA reads 0 on an ILI9341.
static uint8_t readPanelId() {
    lgfx::pinMode(PIN_TFT_CS, lgfx::pin_mode_t::output);
    bus.beginTransaction();
    lgfx::gpio_hi(PIN_TFT_CS);
    bus.writeCommand(0, 8);
    bus.wait();
    lgfx::gpio_lo(PIN_TFT_CS);
    bus.writeCommand(0xDA, 8);
    bus.beginRead(0);
    uint8_t id = bus.readData(8) & 0xFF;
    bus.endTransaction();
    lgfx::gpio_hi(PIN_TFT_CS);
    return id;
}

template <typename Panel>
static void usePanel(Panel& panel, int rotation) {
    panel.bus(&bus);
    auto cfg            = panel.config();
    cfg.pin_cs          = PIN_TFT_CS;
    cfg.offset_rotation = rotation;
    cfg.bus_shared      = false;
    panel.config(cfg);
    display.setPanel(&panel);
}

// The touch chip tells the two boards apart: only the capacitive one answers on I2C.
static bool findCapacitiveTouch() {
    pinMode(PIN_CST_RST, OUTPUT);
    digitalWrite(PIN_CST_RST, LOW);
    delay(10);
    digitalWrite(PIN_CST_RST, HIGH);
    delay(60);
    Wire.begin(PIN_CST_SDA, PIN_CST_SCL, 100000);
    Wire.setTimeOut(20);
    for (int i = 0; i < 5; i++) {
        Wire.beginTransmission(CST_ADDR);
        if (Wire.endTransmission() == 0) return true;
        delay(10);
    }
    Wire.end();
    return false;
}

void cydBegin() {
    auto cfg        = bus.config();
    cfg.spi_host    = HSPI_HOST;
    cfg.freq_write  = 40000000;
    cfg.freq_read   = 16000000;
    cfg.dma_channel = SPI_DMA_CH_AUTO;
    cfg.pin_mosi    = 13;
    cfg.pin_miso    = 12;
    cfg.pin_sclk    = 14;
    cfg.pin_dc      = 2;
    cfg.spi_mode    = 0;
    cfg.spi_3wire   = false;
    bus.config(cfg);
    bus.init();

    if (readPanelId() == 0) {
        usePanel(ili9341, 2);
    } else {
        usePanel(st7789, 0);
    }
    display.init();
    display.setRotation(FLIP_SCREEN ? 3 : 1);
    display.fillScreen(TFT_BLACK);

    capacitive = findCapacitiveTouch();
    Serial.printf("%s touch board\n", capacitive ? "Capacitive" : "Resistive");
    if (!capacitive) {
        pinMode(PIN_XPT_CS, OUTPUT);
        digitalWrite(PIN_XPT_CS, HIGH);
        pinMode(PIN_XPT_IRQ, INPUT);
    }
    int backlight = capacitive ? 27 : 21;
    pinMode(backlight, OUTPUT);
    digitalWrite(backlight, HIGH);

    pinMode(PIN_BOOT, INPUT_PULLUP);
    ledcSetup(SPEAKER_CHANNEL, 2000, 10);
    ledcAttachPin(PIN_SPEAKER, SPEAKER_CHANNEL);
    ledcWrite(SPEAKER_CHANNEL, 0);
}

static bool touchedNow() {
    if (digitalRead(PIN_BOOT) == LOW) return true;
    if (!capacitive) return digitalRead(PIN_XPT_IRQ) == LOW;
    // The chip sleeps when idle and does not answer: that counts as no touch.
    Wire.beginTransmission(CST_ADDR);
    Wire.write(0x02);  // number of fingers
    if (Wire.endTransmission() != 0) return false;
    if (Wire.requestFrom(CST_ADDR, (uint8_t)1) != 1) return false;
    int fingers = Wire.read() & 0x0F;
    return fingers == 1 || fingers == 2;
}

bool cydTapped() {
    if (!touchedNow()) return false;
    delay(10);  // GPIO36 can glitch low while the radio is busy
    return touchedNow();
}

void cydTone(uint32_t hz) {
    static uint32_t current = 0;
    if (hz == current) return;
    current = hz;
    ledcWriteTone(SPEAKER_CHANNEL, hz);
}
