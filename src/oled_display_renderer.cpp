#include "oled_display_renderer.h"

#include <Arduino.h>
#include <Wire.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

namespace {

constexpr uint8_t kMacAppleLogo[] PROGMEM = {
    0x00, 0x00, 0x0F, 0x80, 0x00, 0x00, 0x1F, 0xC0,
    0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x7F, 0x00,
    0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0xF8, 0x00,
    0x00, 0x00, 0xE0, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0xFC, 0x3F, 0x80, 0x0F, 0xFE, 0x7F, 0xF0,
    0x1F, 0xFF, 0xFF, 0xF0, 0x3F, 0xFF, 0xFF, 0xF8,
    0x3F, 0xFF, 0xFF, 0xF8, 0x7F, 0xFF, 0xFF, 0xE0,
    0x7F, 0xFF, 0xFF, 0x80, 0x7F, 0xFF, 0xFF, 0x00,
    0x7F, 0xFF, 0xFE, 0x00, 0x7F, 0xFF, 0xFE, 0x00,
    0x7F, 0xFF, 0xFE, 0x00, 0x7F, 0xFF, 0xFF, 0x00,
    0x7F, 0xFF, 0xFF, 0x80, 0x7F, 0xFF, 0xFF, 0xE0,
    0x3F, 0xFF, 0xFF, 0xF8, 0x3F, 0xFF, 0xFF, 0xF8,
    0x1F, 0xFF, 0xFF, 0xF8, 0x1F, 0xFF, 0xFF, 0xF0,
    0x0F, 0xFF, 0xFF, 0xE0, 0x07, 0xFF, 0xFF, 0xC0,
    0x03, 0xFE, 0x7F, 0x80, 0x01, 0xFC, 0x3F, 0x00,
    0x00, 0xF8, 0x1E, 0x00, 0x00, 0x00, 0x00, 0x00
};

// Crisp 7x10 tabular numeric glyphs ('0'..'9', '.', 'K', '-') for dashboard prices
constexpr uint8_t kMedPriceGlyphs[][10] PROGMEM = {
    {0x7C, 0xC6, 0xCE, 0xD6, 0xE6, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C},  // 0: '0'
    {0x18, 0x38, 0x78, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x7E},  // 1: '1'
    {0x7C, 0xC6, 0x06, 0x06, 0x1C, 0x38, 0x60, 0xC0, 0xC6, 0xFE},  // 2: '2'
    {0x7C, 0xC6, 0x06, 0x06, 0x3C, 0x06, 0x06, 0x06, 0xC6, 0x7C},  // 3: '3'
    {0x0C, 0x1C, 0x3C, 0x6C, 0xCC, 0xCC, 0xFE, 0x0C, 0x0C, 0x0C},  // 4: '4'
    {0xFE, 0xC0, 0xC0, 0xFC, 0x06, 0x06, 0x06, 0x06, 0xC6, 0x7C},  // 5: '5'
    {0x7C, 0xC6, 0xC0, 0xC0, 0xFC, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C},  // 6: '6'
    {0xFE, 0xC6, 0x06, 0x0C, 0x18, 0x18, 0x30, 0x30, 0x30, 0x30},  // 7: '7'
    {0x7C, 0xC6, 0xC6, 0xC6, 0x7C, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C},  // 8: '8'
    {0x7C, 0xC6, 0xC6, 0xC6, 0x7E, 0x06, 0x06, 0x06, 0xC6, 0x7C},  // 9: '9'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0x60},  // 10: '.'
    {0xC6, 0xCC, 0xD8, 0xF0, 0xE0, 0xF0, 0xD8, 0xCC, 0xC6, 0xC6},  // 11: 'K'
    {0x00, 0x00, 0x00, 0x00, 0x7C, 0x7C, 0x00, 0x00, 0x00, 0x00},  // 12: '-'
};

int8_t findMedGlyphIndex(char ch, uint8_t &outAdvance) {
    if (ch >= '0' && ch <= '9') {
        outAdvance = 8;
        return static_cast<int8_t>(ch - '0');
    }
    if (ch == '.') {
        outAdvance = 4;
        return 10;
    }
    if (ch == 'K' || ch == 'k') {
        outAdvance = 8;
        return 11;
    }
    if (ch == '-') {
        outAdvance = 7;
        return 12;
    }
    outAdvance = 0;
    return -1;
}

void drawMediumPriceRightAligned(Adafruit_SSD1306 &oled, const char *text, int16_t rightX, int16_t topY) {
    if (!text || text[0] == '\0') {
        return;
    }
    int16_t totalW = 0;
    for (size_t i = 0; text[i] != '\0'; ++i) {
        uint8_t adv = 0;
        if (findMedGlyphIndex(text[i], adv) >= 0) {
            totalW += adv;
        }
    }
    if (totalW <= 0) {
        return;
    }
    int16_t curX = rightX - totalW + 1;
    if (curX < 40) {
        curX = 40;
    }
    for (size_t i = 0; text[i] != '\0'; ++i) {
        uint8_t adv = 0;
        const int8_t idx = findMedGlyphIndex(text[i], adv);
        if (idx >= 0) {
            oled.drawBitmap(curX, topY, kMedPriceGlyphs[idx], 8, 10, SSD1306_WHITE);
            curX += adv;
        }
    }
}

void formatCompactPrice(float price, char *buf, size_t bufSize) {
    if (!isfinite(price) || price <= 0.0f) {
        snprintf(buf, bufSize, "---");
        return;
    }
    if (price >= 100000.0f) {
        snprintf(buf, bufSize, "%.1fK", price / 1000.0f);
    } else if (price >= 10000.0f) {
        snprintf(buf, bufSize, "%.0f", price);
    } else if (price >= 100.0f) {
        snprintf(buf, bufSize, "%.1f", price);
    } else {
        snprintf(buf, bufSize, "%.2f", price);
    }
}

void formatSignedPct(float pct, char *buf, size_t bufSize) {
    if (!isfinite(pct)) {
        snprintf(buf, bufSize, "--");
        return;
    }
    if (pct >= 99.9f) {
        snprintf(buf, bufSize, "+99%%");
    } else if (pct <= -99.9f) {
        snprintf(buf, bufSize, "-99%%");
    } else {
        snprintf(buf, bufSize, "%+.1f%%", pct);
    }
}

}  // namespace

OledDisplayRenderer::OledDisplayRenderer()
    : oled_(OLED_WIDTH, OLED_HEIGHT, &Wire, -1),
      available_(false),
      detectedAddr_(0) {}

bool OledDisplayRenderer::probeAddress(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}

bool OledDisplayRenderer::begin() {
    Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
    Wire.setClock(OLED_I2C_FREQ_HZ);
    Wire.setTimeOut(50);

    if (probeAddress(OLED_ADDR_PRIMARY)) {
        detectedAddr_ = OLED_ADDR_PRIMARY;
    } else if (probeAddress(OLED_ADDR_SECONDARY)) {
        detectedAddr_ = OLED_ADDR_SECONDARY;
    } else {
        available_ = false;
        detectedAddr_ = 0;
        return false;
    }

    if (!oled_.begin(SSD1306_SWITCHCAPVCC, detectedAddr_, true, false)) {
        available_ = false;
        detectedAddr_ = 0;
        return false;
    }

    available_ = true;
    oled_.setTextWrap(false);
    oled_.cp437(true);
    oled_.clearDisplay();
    oled_.display();
    return true;
}

void OledDisplayRenderer::drawCenteredText(
    const char *text, int16_t y, uint8_t size, uint16_t color
) {
    if (!text || text[0] == '\0') {
        return;
    }
    oled_.setTextSize(size);
    oled_.setTextColor(color);
    int16_t x1 = 0;
    int16_t y1 = 0;
    uint16_t w = 0;
    uint16_t h = 0;
    oled_.getTextBounds(text, 0, y, &x1, &y1, &w, &h);
    int16_t x = (static_cast<int16_t>(OLED_WIDTH) - static_cast<int16_t>(w)) / 2;
    if (x < 0) {
        x = 0;
    }
    oled_.setCursor(x, y);
    oled_.print(text);
}

void OledDisplayRenderer::drawRightAlignedText(
    const char *text, int16_t rightX, int16_t y, uint8_t size
) {
    if (!text || text[0] == '\0') {
        return;
    }
    oled_.setTextSize(size);
    oled_.setTextColor(SSD1306_WHITE);
    int16_t x1 = 0;
    int16_t y1 = 0;
    uint16_t w = 0;
    uint16_t h = 0;
    oled_.getTextBounds(text, 0, y, &x1, &y1, &w, &h);
    int16_t x = rightX - static_cast<int16_t>(w);
    if (x < 0) {
        x = 0;
    }
    oled_.setCursor(x, y);
    oled_.print(text);
}

void OledDisplayRenderer::drawStatusHeader(
    const char *title, uint8_t armedAlarmCount, bool wifiConnected
) {
    oled_.setTextSize(1);
    oled_.setTextColor(SSD1306_WHITE);
    oled_.setCursor(0, 1);
    oled_.print(title ? title : "");

    if (!wifiConnected) {
        drawRightAlignedText("NO-WF", 127, 1, 1);
    } else if (armedAlarmCount > 0) {
        char almBuf[12];
        snprintf(almBuf, sizeof(almBuf), "ALM:%u", static_cast<unsigned>(armedAlarmCount));
        drawRightAlignedText(almBuf, 127, 1, 1);
    }
    oled_.drawFastHLine(0, 10, OLED_WIDTH, SSD1306_WHITE);
}

void OledDisplayRenderer::showSplash(const char *title, const char *subtitle) {
    (void)title;
    if (!available_) {
        return;
    }
    oled_.clearDisplay();
    oled_.drawBitmap(48, 6, kMacAppleLogo, 32, 32, SSD1306_WHITE);
    drawCenteredText((subtitle && subtitle[0]) ? subtitle : "buildtrace.dev", 47, 1);
    oled_.display();
}

void OledDisplayRenderer::showApSetup(const char *apSsid, const char *ipStr) {
    if (!available_) {
        return;
    }
    oled_.clearDisplay();
    oled_.fillRect(0, 0, OLED_WIDTH, 12, SSD1306_WHITE);
    oled_.setTextSize(1);
    oled_.setTextColor(SSD1306_BLACK);
    oled_.setCursor(10, 2);
    oled_.print("WIFI KURULUM MODU");

    oled_.setTextColor(SSD1306_WHITE);
    oled_.setCursor(0, 16);
    oled_.print("1. Wi-Fi'ye baglan:");
    oled_.setCursor(0, 27);
    oled_.print(apSsid ? apSsid : "");
    oled_.setCursor(0, 41);
    oled_.print("2. Tarayicida ac:");
    oled_.setCursor(0, 52);
    oled_.print(ipStr ? ipStr : "192.168.4.1");
    oled_.display();
}

void OledDisplayRenderer::showMessage(const char *title, const char *detail, bool isError) {
    if (!available_) {
        return;
    }
    oled_.clearDisplay();
    if (isError) {
        oled_.fillRect(0, 0, OLED_WIDTH, 12, SSD1306_WHITE);
        oled_.setTextSize(1);
        oled_.setTextColor(SSD1306_BLACK);
        oled_.setCursor(4, 2);
        oled_.print("BILGI / HATA");
    } else {
        oled_.drawFastHLine(0, 11, OLED_WIDTH, SSD1306_WHITE);
        oled_.setTextSize(1);
        oled_.setTextColor(SSD1306_WHITE);
        oled_.setCursor(4, 2);
        oled_.print("MINI FINANS");
    }
    drawCenteredText(title, 22, 1);
    drawCenteredText(detail, 38, 1);
    oled_.display();
}

void OledDisplayRenderer::renderDashboard(const DashboardViewModel &vm) {
    if (!available_) {
        return;
    }

    oled_.clearDisplay();

    char headerTitle[16];
    if (vm.toast[0] != '\0') {
        snprintf(headerTitle, sizeof(headerTitle), "%.14s", vm.toast);
    } else if (vm.refreshing) {
        snprintf(headerTitle, sizeof(headerTitle), "GUNCEL...");
    } else if (!vm.wifiConnected) {
        snprintf(headerTitle, sizeof(headerTitle), "WIFI YOK");
    } else {
        snprintf(headerTitle, sizeof(headerTitle), "FINANS");
    }
    drawStatusHeader(headerTitle, vm.armedAlarmCount, vm.wifiConnected);

    constexpr int16_t kRowStartY = 16;
    constexpr int16_t kRowStepY = 17;

    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        const int16_t y = kRowStartY + static_cast<int16_t>(i) * kRowStepY;

        char shortBuf[10];
        const bool hasAlarm = vm.slots[i].alarm.enabled &&
                              (vm.slots[i].alarm.abovePrice > 0.0f || vm.slots[i].alarm.belowPrice > 0.0f);
        snprintf(shortBuf, sizeof(shortBuf), "%s%.6s", hasAlarm ? "*" : "", vm.slots[i].shortLabel);

        char priceBuf[12];
        char pctBuf[10];
        if (vm.quotes[i].valid) {
            formatCompactPrice(vm.quotes[i].price, priceBuf, sizeof(priceBuf));
            formatSignedPct(vm.quotes[i].dayChangePct, pctBuf, sizeof(pctBuf));
        } else {
            snprintf(priceBuf, sizeof(priceBuf), "---");
            snprintf(pctBuf, sizeof(pctBuf), "--");
        }

        oled_.setTextSize(1);
        oled_.setTextColor(SSD1306_WHITE);
        oled_.setCursor(0, y + 2);
        oled_.print(shortBuf);

        drawMediumPriceRightAligned(oled_, priceBuf, 89, y);
        drawRightAlignedText(pctBuf, 127, y + 2, 1);
    }

    oled_.display();
}

void OledDisplayRenderer::renderDetail(const DetailViewModel &vm) {
    if (!available_) {
        return;
    }

    oled_.clearDisplay();

    // Header (y = 0..10)
    const ChartSeries &c = vm.chart;
    const char *rangeLbl = chartRangeShortLabel(c.range);
    oled_.setTextSize(1);
    char titleBuf[18];
    snprintf(titleBuf, sizeof(titleBuf), "%.10s %s", c.label, rangeLbl);
    oled_.setTextColor(SSD1306_WHITE);
    oled_.setCursor(0, 1);
    oled_.print(titleBuf);

    if (c.valid) {
        char periodPctBuf[12];
        formatSignedPct(c.periodChangePct, periodPctBuf, sizeof(periodPctBuf));
        drawRightAlignedText(periodPctBuf, 127, 1, 1);
    }
    oled_.drawFastHLine(0, 11, OLED_WIDTH, SSD1306_WHITE);

    // Subheader (y = 13..20): Price + Currency on left, Daily % on right
    if (c.valid) {
        char priceBuf[12];
        char priceCurBuf[18];
        formatCompactPrice(c.price, priceBuf, sizeof(priceBuf));
        snprintf(priceCurBuf, sizeof(priceCurBuf), "%s %.3s", priceBuf, c.currency);
        oled_.setTextColor(SSD1306_WHITE);
        oled_.setCursor(0, 13);
        oled_.print(priceCurBuf);

        char dayBuf[14];
        char pctOnly[10];
        formatSignedPct(c.dayChangePct, pctOnly, sizeof(pctOnly));
        snprintf(dayBuf, sizeof(dayBuf), "G:%s", pctOnly);
        drawRightAlignedText(dayBuf, 127, 13, 1);
    } else {
        oled_.setTextColor(SSD1306_WHITE);
        oled_.setCursor(0, 13);
        oled_.print(c.label);
    }

    // Chart area (x = 0..127, y = 22..52)
    constexpr int16_t kBoxX = 0;
    constexpr int16_t kBoxY = 22;
    constexpr int16_t kBoxW = 128;
    constexpr int16_t kBoxH = 31;
    oled_.drawRect(kBoxX, kBoxY, kBoxW, kBoxH, SSD1306_WHITE);

    if (c.loading) {
        drawCenteredText("Yukleniyor...", kBoxY + 11, 1);
    } else if (!c.valid || c.pointCount < 2) {
        drawCenteredText("Veri yok", kBoxY + 11, 1);
    } else {
        constexpr int16_t kPlotX0 = kBoxX + 2;
        constexpr int16_t kPlotX1 = kBoxX + kBoxW - 3;
        constexpr int16_t kPlotY0 = kBoxY + 2;
        constexpr int16_t kPlotY1 = kBoxY + kBoxH - 3;
        const float span = c.periodMax - c.periodMin;

        auto mapY = [&](float val) -> int16_t {
            if (span <= 1e-6f) {
                return (kPlotY0 + kPlotY1) / 2;
            }
            float norm = (val - c.periodMin) / span;
            if (norm < 0.0f) norm = 0.0f;
            if (norm > 1.0f) norm = 1.0f;
            return kPlotY1 - static_cast<int16_t>(norm * static_cast<float>(kPlotY1 - kPlotY0));
        };

        if (c.prevClose >= c.periodMin && c.prevClose <= c.periodMax && span > 1e-6f) {
            const int16_t baseY = mapY(c.prevClose);
            for (int16_t x = kPlotX0; x <= kPlotX1; x += 4) {
                oled_.drawPixel(x, baseY, SSD1306_WHITE);
            }
        }

        int16_t prevX = kPlotX0;
        int16_t prevY = mapY(c.points[0]);
        for (uint8_t i = 1; i < c.pointCount; ++i) {
            const int16_t curX =
                kPlotX0 + static_cast<int16_t>((static_cast<int32_t>(i) * (kPlotX1 - kPlotX0)) /
                                               (c.pointCount - 1));
            const int16_t curY = mapY(c.points[i]);
            oled_.drawLine(prevX, prevY, curX, curY, SSD1306_WHITE);
            prevX = curX;
            prevY = curY;
        }
    }

    // Footer (y = 55..63)
    if (vm.toast[0] != '\0') {
        drawCenteredText(vm.toast, 55, 1);
    } else if (c.valid) {
        char minBuf[12];
        char maxBuf[12];
        char leftBuf[16];
        char rightBuf[16];
        formatCompactPrice(c.periodMin, minBuf, sizeof(minBuf));
        formatCompactPrice(c.periodMax, maxBuf, sizeof(maxBuf));
        snprintf(leftBuf, sizeof(leftBuf), "L:%s", minBuf);
        snprintf(rightBuf, sizeof(rightBuf), "H:%s", maxBuf);
        oled_.setTextColor(SSD1306_WHITE);
        oled_.setCursor(0, 55);
        oled_.print(leftBuf);
        drawRightAlignedText(rightBuf, 127, 55, 1);
    }

    oled_.display();
}

void OledDisplayRenderer::renderAlarm(const ActiveAlarmInfo &alarm, bool blinkOn) {
    if (!available_) {
        return;
    }

    oled_.clearDisplay();

    // Blinking alert banner header (y = 0..11)
    if (blinkOn) {
        oled_.fillRect(0, 0, OLED_WIDTH, 12, SSD1306_WHITE);
        drawCenteredText("!! FIYAT ALARMI !!", 2, 1, SSD1306_BLACK);
    } else {
        oled_.drawRect(0, 0, OLED_WIDTH, 12, SSD1306_WHITE);
        drawCenteredText("!! FIYAT ALARMI !!", 2, 1, SSD1306_WHITE);
    }

    // Instrument label at size 2 (max 10 chars fits 128px comfortably)
    char lbl[12];
    snprintf(lbl, sizeof(lbl), "%.10s", alarm.label);
    drawCenteredText(lbl, 16, 2);

    // Direction message
    const char *dirMsg = (alarm.direction == AlarmDirection::BELOW)
                             ? "HEDEF ALTINA DUSTU"
                             : "HEDEF USTUNE CIKTI";
    drawCenteredText(dirMsg, 35, 1);

    // Live price vs target
    char priceBuf[12];
    char targetBuf[12];
    char cmpBuf[36];
    formatCompactPrice(alarm.triggerPrice, priceBuf, sizeof(priceBuf));
    formatCompactPrice(alarm.targetPrice, targetBuf, sizeof(targetBuf));
    const char *op = (alarm.direction == AlarmDirection::BELOW) ? "<=" : ">=";
    snprintf(cmpBuf, sizeof(cmpBuf), "%s %s %s %.3s", priceBuf, op, targetBuf, alarm.currency);
    drawCenteredText(cmpBuf, 45, 1);

    drawCenteredText("DOKUN: SUSTUR", 56, 1);

    oled_.display();
}
