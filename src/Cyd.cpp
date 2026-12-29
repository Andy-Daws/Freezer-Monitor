#include <Arduino.h>
#include <Wire.h>
#include <driver/i2c.h>
#include "Cyd.h"
#include "config.h"

LGFX_Device display;

static lgfx::Bus_SPI       bus;
static lgfx::Panel_ST7789  st7789;
static lgfx::Panel_ILI9341 ili9341;

static lgfx::Touch_CST816S cst816s;
static lgfx::Touch_XPT2046 xpt2046;

constexpr int     PIN_TFT_CS      = 15;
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
    bool found = false;
    for (int i = 0; i < 5 && !found; i++) {
        Wire.beginTransmission(CST_ADDR);
        found = Wire.endTransmission() == 0;
        delay(10);
    }
    Wire.end();  // LovyanGFX takes the bus over from here
    return found;
}

// Touch settings are the ones proven in the FluidDial pendant firmware.
static void useCapacitiveTouch(int panelRotation) {
    auto cfg            = cst816s.config();
    cfg.i2c_port        = I2C_NUM_0;
    cfg.pin_sda         = PIN_CST_SDA;
    cfg.pin_scl         = PIN_CST_SCL;
    cfg.pin_rst         = PIN_CST_RST;
    cfg.pin_int         = -1;
    cfg.offset_rotation = panelRotation;
    cfg.freq            = 400000;
    cfg.x_max           = 240;
    cfg.y_max           = 320;
    cst816s.config(cfg);
    display.getPanel()->setTouch(&cst816s);
    display.getPanel()->initTouch();
}

static void useResistiveTouch(int panelRotation) {
    auto cfg            = xpt2046.config();
    cfg.x_min           = 300;
    cfg.x_max           = 3900;
    cfg.y_min           = 3700;
    cfg.y_max           = 200;
    cfg.pin_int         = -1;
    cfg.bus_shared      = false;
    cfg.spi_host        = -1;  // software SPI
    cfg.pin_sclk        = 25;
    cfg.pin_mosi        = 32;
    cfg.pin_miso        = 39;
    cfg.pin_cs          = 33;
    cfg.offset_rotation = panelRotation ^ 2;
    xpt2046.config(cfg);
    display.getPanel()->setTouch(&xpt2046);
    display.getPanel()->initTouch();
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

    int panelRotation = readPanelId() == 0 ? 2 : 0;
    if (panelRotation == 2) {
        usePanel(ili9341, panelRotation);
    } else {
        usePanel(st7789, panelRotation);
    }
    display.init();
    display.setRotation(FLIP_SCREEN ? 3 : 1);
    display.fillScreen(TFT_BLACK);

    bool capacitive = findCapacitiveTouch();
    Serial.printf("%s touch board\n", capacitive ? "Capacitive" : "Resistive");
    if (capacitive) {
        useCapacitiveTouch(panelRotation);
    } else {
        useResistiveTouch(panelRotation);
    }
    int backlight = capacitive ? 27 : 21;
    pinMode(backlight, OUTPUT);
    digitalWrite(backlight, HIGH);

    pinMode(PIN_BOOT, INPUT_PULLUP);
    ledcSetup(SPEAKER_CHANNEL, 2000, 10);
    ledcAttachPin(PIN_SPEAKER, SPEAKER_CHANNEL);
    ledcWrite(SPEAKER_CHANNEL, 0);
}

bool cydTouch(int& x, int& y) {
    lgfx::touch_point_t point;
    if (!display.getTouch(&point, 1)) return false;
    x = point.x;
    y = point.y;
    return true;
}

bool cydBootPressed() {
    return digitalRead(PIN_BOOT) == LOW;
}

void cydTone(uint32_t hz) {
    static uint32_t current = 0;
    if (hz == current) return;
    current = hz;
    ledcWriteTone(SPEAKER_CHANNEL, hz);
}
