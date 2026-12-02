#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stddef.h>

#include "app_types.h"

/**
 * Fetches live quotes, historical chart series, and symbol search results from Yahoo Finance.
 * All outbound TLS connections are serialized with an internal FreeRTOS mutex.
 */
class FinanceClient {
public:
    FinanceClient();

    /**
     * Initializes the internal network mutex.
     */
    bool begin();

    /**
     * Fetches current prices, daily changes, and 5-day sparklines for all 4 slots in one request.
     */
    bool fetchDashboardSpark(const InstrumentSlot slots[SLOT_COUNT], QuoteData outQuotes[SLOT_COUNT]);

    /**
     * Fetches historical close prices and metadata for a single slot and time range.
     */
    bool fetchDetailChart(const InstrumentSlot &slot, ChartRange range, ChartSeries &outSeries);

    /**
     * Searches Yahoo Finance symbols matching query text.
     */
    bool searchSymbols(const char *query, SymbolSearchHit *outHits, size_t maxHits, size_t &outCount);

private:
    SemaphoreHandle_t netMutex_;

    bool httpGetJsonDoc(const String &pathAndQuery, JsonDocument &doc, const JsonDocument *filter = nullptr);
    bool performGetJson(const String &url, int &outHttpCode, JsonDocument &doc, const JsonDocument *filter);
};
