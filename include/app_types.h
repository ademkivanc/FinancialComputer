#pragma once

#include <stddef.h>
#include <stdint.h>

constexpr size_t SLOT_COUNT = 3;
constexpr size_t MAX_SPARK_POINTS = 16;
constexpr size_t MAX_CHART_POINTS = 48;

enum class ViewMode {
    DASHBOARD,
    DETAIL
};

enum class ChartRange : uint8_t {
    RANGE_1D = 0,
    RANGE_1W = 1,
    RANGE_1M = 2,
    RANGE_1Y = 3
};

enum class AlertSoundMode : uint8_t {
    TURKISH_VOICE = 0,
    SILENT = 2
};

enum class AlarmDirection : uint8_t {
    NONE = 0,
    ABOVE = 1,
    BELOW = 2
};

struct SlotAlarm {
    bool enabled;
    float abovePrice;
    float belowPrice;
};

struct InstrumentSlot {
    char symbol[24];
    char label[12];
    char shortLabel[8];
    char currency[6];
    SlotAlarm alarm;
};

struct AppSettings {
    char wifiSsid[64];
    char wifiPass[64];
    InstrumentSlot slots[SLOT_COUNT];
    uint16_t refreshIntervalSec;
    AlertSoundMode soundMode;
    uint8_t soundVolume;
};

struct QuoteData {
    bool valid;
    float price;
    float dayChange;
    float dayChangePct;
    float weekChangePct;
    float spark[MAX_SPARK_POINTS];
    uint8_t sparkCount;
    uint32_t updatedAtMs;
    char currency[6];
};

struct ChartSeries {
    bool valid;
    bool loading;
    ChartRange range;
    char symbol[24];
    char label[12];
    char currency[6];
    float price;
    float dayChangePct;
    float periodChangePct;
    float periodMin;
    float periodMax;
    float prevClose;
    float dayHigh;
    float dayLow;
    float points[MAX_CHART_POINTS];
    uint8_t pointCount;
    uint32_t updatedAtMs;
};

struct ActiveAlarmInfo {
    bool active;
    uint8_t slotIndex;
    AlarmDirection direction;
    float triggerPrice;
    float targetPrice;
    char label[12];
    char symbol[24];
    char currency[6];
    uint32_t triggeredAtMs;
};

struct DashboardViewModel {
    InstrumentSlot slots[SLOT_COUNT];
    QuoteData quotes[SLOT_COUNT];
    bool refreshing;
    bool wifiConnected;
    uint8_t armedAlarmCount;
    bool blinkOn;
    char toast[24];
};

struct DetailViewModel {
    uint8_t slotIndex;
    ChartSeries chart;
    uint8_t armedAlarmCount;
    bool blinkOn;
    char toast[24];
};

struct SymbolSearchHit {
    char symbol[24];
    char shortName[32];
    char exchange[12];
    char type[12];
};

/**
 * Returns short ASCII display label for a chart range (1G, 1H, 1A, 1Y).
 */
inline const char *chartRangeShortLabel(ChartRange range) {
    switch (range) {
        case ChartRange::RANGE_1D: return "1G";
        case ChartRange::RANGE_1W: return "1H";
        case ChartRange::RANGE_1M: return "1A";
        case ChartRange::RANGE_1Y: return "1Y";
        default: return "1H";
    }
}

/**
 * Maps ChartRange to Yahoo Finance /v8/finance/spark query parameters.
 */
inline void chartRangeYahooParams(ChartRange range, const char *&rangeStr, const char *&intervalStr) {
    switch (range) {
        case ChartRange::RANGE_1D:
            rangeStr = "1d";
            intervalStr = "30m";
            break;
        case ChartRange::RANGE_1W:
            rangeStr = "5d";
            intervalStr = "1h";
            break;
        case ChartRange::RANGE_1M:
            rangeStr = "1mo";
            intervalStr = "1d";
            break;
        case ChartRange::RANGE_1Y:
            rangeStr = "1y";
            intervalStr = "1wk";
            break;
        default:
            rangeStr = "5d";
            intervalStr = "1h";
            break;
    }
}
