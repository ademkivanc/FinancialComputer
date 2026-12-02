#pragma once

#include <Adafruit_SSD1306.h>
#include <stdint.h>

#include "display_renderer.h"

/**
 * 128x64 I2C SSD1306 OLED implementation of IDisplayRenderer.
 */
class OledDisplayRenderer : public IDisplayRenderer {
public:
    OledDisplayRenderer();

    bool begin() override;
    bool isAvailable() const override { return available_; }
    uint8_t address() const override { return detectedAddr_; }

    void showSplash(const char *title, const char *subtitle) override;
    void showApSetup(const char *apSsid, const char *ipStr) override;
    void showMessage(const char *title, const char *detail, bool isError = false) override;
    void renderDashboard(const DashboardViewModel &vm) override;
    void renderDetail(const DetailViewModel &vm) override;
    void renderAlarm(const ActiveAlarmInfo &alarm, bool blinkOn) override;

private:
    Adafruit_SSD1306 oled_;
    bool available_;
    uint8_t detectedAddr_;

    bool probeAddress(uint8_t addr);
    void drawCenteredText(const char *text, int16_t y, uint8_t size, uint16_t color = SSD1306_WHITE);
    void drawRightAlignedText(const char *text, int16_t rightX, int16_t y, uint8_t size = 1);
    void drawStatusHeader(const char *title, uint8_t armedAlarmCount, bool wifiConnected);
};
