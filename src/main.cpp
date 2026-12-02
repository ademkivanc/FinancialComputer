#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app_types.h"
#include "audio_alert.h"
#include "config.h"
#include "display_renderer.h"
#include "finance_client.h"
#include "oled_display_renderer.h"
#include "settings_store.h"
#include "web_portal.h"

namespace {

const char *resetReasonName(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_POWERON: return "POWERON";
        case ESP_RST_EXT: return "EXT";
        case ESP_RST_SW: return "SW";
        case ESP_RST_PANIC: return "PANIC";
        case ESP_RST_INT_WDT: return "INT_WDT";
        case ESP_RST_TASK_WDT: return "TASK_WDT";
        case ESP_RST_WDT: return "WDT";
        case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        case ESP_RST_SDIO: return "SDIO";
        default: return "OTHER";
    }
}

constexpr uint32_t kNotifSpark = (1UL << 0);
constexpr uint32_t kNotifDetail = (1UL << 1);

SettingsStore g_store;
FinanceClient g_finance;
AudioAlert g_audio;
OledDisplayRenderer g_oledRenderer;
IDisplayRenderer *g_display = &g_oledRenderer;
WebPortal g_webPortal;

SemaphoreHandle_t g_stateMutex = nullptr;
TaskHandle_t g_financeTaskHandle = nullptr;

// Shared state protected by g_stateMutex
AppSettings g_settings;
QuoteData g_quotes[SLOT_COUNT]{};
ChartSeries g_detailChart{};
ViewMode g_viewMode = ViewMode::DASHBOARD;
uint8_t g_activeSlot = 0;
ChartRange g_activeRange = ChartRange::RANGE_1W;
bool g_refreshing = false;
uint32_t g_lastSparkRefreshMs = 0;
uint32_t g_lastSparkAttemptMs = 0;
uint32_t g_refreshStartedMs = 0;
uint8_t g_lowHeapStreak = 0;

// Alarm state protected by g_stateMutex
bool g_aboveTriggered[SLOT_COUNT]{};
bool g_belowTriggered[SLOT_COUNT]{};
ActiveAlarmInfo g_activeAlarm{};
uint32_t g_lastAlarmAudioMs = 0;
uint8_t g_alarmAudioCount = 0;

// UI loop state
char g_toast[24] = "";
uint32_t g_toastUntilMs = 0;
uint32_t g_lastUiDrawMs = 0;
bool g_uiDirty = true;
volatile uint8_t g_lastWifiDisconnectReason = 0;
volatile bool g_wifiGotIpPending = false;

void setToast(const char *msg) {
    if (!msg) {
        return;
    }
    snprintf(g_toast, sizeof(g_toast), "%.23s", msg);
    g_toastUntilMs = millis() + TOAST_DURATION_MS;
    g_uiDirty = true;
}

void triggerFinanceFetch(uint32_t bits) {
    if (g_financeTaskHandle != nullptr) {
        xTaskNotify(g_financeTaskHandle, bits, eSetBits);
    }
}

uint8_t countArmedAlarms(const AppSettings &cfg) {
    uint8_t count = 0;
    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        if (cfg.slots[i].alarm.enabled &&
            (cfg.slots[i].alarm.abovePrice > 0.0f || cfg.slots[i].alarm.belowPrice > 0.0f)) {
            ++count;
        }
    }
    return count;
}

void evaluateAlarmsLocked(const AppSettings &cfg, const QuoteData quotes[SLOT_COUNT]) {
    bool playNow = false;
    char playSymbol[24] = "";
    char playLabel[12] = "";
    AlarmDirection playDir = AlarmDirection::NONE;
    AlertSoundMode playMode = cfg.soundMode;
    uint8_t playVol = cfg.soundVolume;

    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        const SlotAlarm &alm = cfg.slots[i].alarm;
        if (!alm.enabled || !quotes[i].valid) {
            g_aboveTriggered[i] = false;
            g_belowTriggered[i] = false;
            continue;
        }

        const float price = quotes[i].price;
        if (alm.abovePrice > 0.0f) {
            if (price >= alm.abovePrice) {
                if (!g_aboveTriggered[i]) {
                    g_aboveTriggered[i] = true;
                    g_activeAlarm.active = true;
                    g_activeAlarm.slotIndex = static_cast<uint8_t>(i);
                    g_activeAlarm.direction = AlarmDirection::ABOVE;
                    g_activeAlarm.triggerPrice = price;
                    g_activeAlarm.targetPrice = alm.abovePrice;
                    strlcpy(g_activeAlarm.label, cfg.slots[i].label, sizeof(g_activeAlarm.label));
                    strlcpy(g_activeAlarm.symbol, cfg.slots[i].symbol, sizeof(g_activeAlarm.symbol));
                    strlcpy(g_activeAlarm.currency, quotes[i].currency, sizeof(g_activeAlarm.currency));
                    g_activeAlarm.triggeredAtMs = millis();

                    g_alarmAudioCount = 1;
                    g_lastAlarmAudioMs = millis();
                    playNow = true;
                    strlcpy(playSymbol, cfg.slots[i].symbol, sizeof(playSymbol));
                    strlcpy(playLabel, cfg.slots[i].label, sizeof(playLabel));
                    playDir = AlarmDirection::ABOVE;
                }
            } else if (g_aboveTriggered[i] && price < alm.abovePrice * (1.0f - ALARM_HYSTERESIS_RATIO)) {
                g_aboveTriggered[i] = false;
            }
        } else {
            g_aboveTriggered[i] = false;
        }

        if (alm.belowPrice > 0.0f) {
            if (price <= alm.belowPrice) {
                if (!g_belowTriggered[i]) {
                    g_belowTriggered[i] = true;
                    g_activeAlarm.active = true;
                    g_activeAlarm.slotIndex = static_cast<uint8_t>(i);
                    g_activeAlarm.direction = AlarmDirection::BELOW;
                    g_activeAlarm.triggerPrice = price;
                    g_activeAlarm.targetPrice = alm.belowPrice;
                    strlcpy(g_activeAlarm.label, cfg.slots[i].label, sizeof(g_activeAlarm.label));
                    strlcpy(g_activeAlarm.symbol, cfg.slots[i].symbol, sizeof(g_activeAlarm.symbol));
                    strlcpy(g_activeAlarm.currency, quotes[i].currency, sizeof(g_activeAlarm.currency));
                    g_activeAlarm.triggeredAtMs = millis();

                    g_alarmAudioCount = 1;
                    g_lastAlarmAudioMs = millis();
                    playNow = true;
                    strlcpy(playSymbol, cfg.slots[i].symbol, sizeof(playSymbol));
                    strlcpy(playLabel, cfg.slots[i].label, sizeof(playLabel));
                    playDir = AlarmDirection::BELOW;
                }
            } else if (g_belowTriggered[i] && price > alm.belowPrice * (1.0f + ALARM_HYSTERESIS_RATIO)) {
                g_belowTriggered[i] = false;
            }
        } else {
            g_belowTriggered[i] = false;
        }
    }

    if (g_activeAlarm.active && g_activeAlarm.slotIndex < SLOT_COUNT) {
        const uint8_t idx = g_activeAlarm.slotIndex;
        if (quotes[idx].valid) {
            g_activeAlarm.triggerPrice = quotes[idx].price;
        }
        const bool stillTriggered =
            (g_activeAlarm.direction == AlarmDirection::ABOVE && g_aboveTriggered[idx]) ||
            (g_activeAlarm.direction == AlarmDirection::BELOW && g_belowTriggered[idx]);
        if (!stillTriggered) {
            g_activeAlarm.active = false;
        }
    }

    if (playNow) {
        Serial.printf("[ALARM] Tetiklendi: %s %s\n",
                      playLabel,
                      playDir == AlarmDirection::BELOW ? "ALTINA DUSTU" : "USTUNE CIKTI");
        g_audio.playAlarm(playSymbol, playLabel, playDir, playMode, playVol);
    }
}

void dismissActiveAlarm() {
    bool wasActive = false;
    if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
        wasActive = g_activeAlarm.active;
        g_activeAlarm.active = false;
        xSemaphoreGive(g_stateMutex);
    }
    g_audio.stop();
    if (wasActive) {
        setToast("ALARM SUSTURULDU");
    }
    g_uiDirty = true;
}

void openDetailView(uint8_t slotIdx, ChartRange range, bool forceFetch) {
    if (slotIdx >= SLOT_COUNT) {
        slotIdx = 0;
    }

    bool needFetch = forceFetch;
    if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
        const bool sameReady = (g_viewMode == ViewMode::DETAIL && g_activeSlot == slotIdx &&
                                g_activeRange == range && g_detailChart.valid);
        g_viewMode = ViewMode::DETAIL;
        g_activeSlot = slotIdx;
        g_activeRange = range;

        if (!sameReady || forceFetch) {
            needFetch = true;
            memset(&g_detailChart, 0, sizeof(g_detailChart));
            g_detailChart.loading = true;
            g_detailChart.range = range;
            strlcpy(g_detailChart.symbol, g_settings.slots[slotIdx].symbol, sizeof(g_detailChart.symbol));
            strlcpy(g_detailChart.label, g_settings.slots[slotIdx].label, sizeof(g_detailChart.label));
            strlcpy(g_detailChart.currency, g_settings.slots[slotIdx].currency, sizeof(g_detailChart.currency));
            if (g_quotes[slotIdx].valid) {
                g_detailChart.price = g_quotes[slotIdx].price;
                g_detailChart.dayChangePct = g_quotes[slotIdx].dayChangePct;
            }
        }
        xSemaphoreGive(g_stateMutex);
    }

    if (needFetch) {
        triggerFinanceFetch(kNotifDetail);
    }
    g_uiDirty = true;
}

void openDashboardView() {
    if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
        g_viewMode = ViewMode::DASHBOARD;
        xSemaphoreGive(g_stateMutex);
    }
    g_uiDirty = true;
}

void financeTask(void *param) {
    (void)param;
    for (;;) {
        uint32_t notifBits = 0;
        xTaskNotifyWait(0, 0xFFFFFFFFUL, &notifBits, pdMS_TO_TICKS(1000));

        bool doSpark = (notifBits & kNotifSpark) != 0;
        bool doDetail = (notifBits & kNotifDetail) != 0;

        uint16_t intervalSec = DEFAULT_REFRESH_INTERVAL_SEC;
        uint32_t lastSparkMs = 0;
        uint32_t lastAttemptMs = 0;
        static InstrumentSlot slotsCopy[SLOT_COUNT];
        static QuoteData fetched[SLOT_COUNT];
        static ChartSeries fetchedChart;
        uint8_t targetSlot = 0;
        ChartRange targetRange = ChartRange::RANGE_1W;

        if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
            intervalSec = g_settings.refreshIntervalSec;
            lastSparkMs = g_lastSparkRefreshMs;
            lastAttemptMs = g_lastSparkAttemptMs;
            memcpy(slotsCopy, g_settings.slots, sizeof(slotsCopy));
            targetSlot = g_activeSlot;
            targetRange = g_activeRange;
            xSemaphoreGive(g_stateMutex);
        }

        const uint32_t now = millis();
        const bool dueByInterval =
            (lastSparkMs == 0 || (now - lastSparkMs) >= static_cast<uint32_t>(intervalSec) * 1000UL);
        const bool lastAttemptFailed = (lastAttemptMs != 0 && lastAttemptMs > lastSparkMs);
        const bool backoffElapsed =
            !lastAttemptFailed || (now - lastAttemptMs) >= FINANCE_RETRY_BACKOFF_MS;
        if (!doSpark && WiFi.status() == WL_CONNECTED && dueByInterval && backoffElapsed) {
            doSpark = true;
        }

        if (doSpark && WiFi.status() == WL_CONNECTED) {
            if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
                g_refreshing = true;
                g_refreshStartedMs = millis();
                xSemaphoreGive(g_stateMutex);
            }
            g_uiDirty = true;

            memset(fetched, 0, sizeof(fetched));
            const bool ok = g_finance.fetchDashboardSpark(slotsCopy, fetched);

            if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
                g_lastSparkAttemptMs = millis();
                if (ok) {
                    memcpy(g_quotes, fetched, sizeof(fetched));
                    g_lastSparkRefreshMs = g_lastSparkAttemptMs;
                    evaluateAlarmsLocked(g_settings, g_quotes);
                }
                g_refreshing = false;
                xSemaphoreGive(g_stateMutex);
            }
            g_uiDirty = true;
            const uint32_t maxBlk = ESP.getMaxAllocHeap();
            Serial.printf("[FINANCE] Dashboard guncellemesi: %s (stackMin=%u B, maxBlk=%u KB)\n",
                          ok ? "OK" : "BASARISIZ",
                          static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
                          static_cast<unsigned>(maxBlk / 1024));
            if (maxBlk < MIN_TLS_CONTIG_HEAP_BYTES) {
                if (++g_lowHeapStreak >= 3) {
                    Serial.println("[MEM] Kritik heap parcalanmasi, yeniden baslatiliyor...");
                    Serial.flush();
                    delay(100);
                    ESP.restart();
                }
            } else {
                g_lowHeapStreak = 0;
            }
        }

        if (doDetail && WiFi.status() == WL_CONNECTED) {
            if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
                targetSlot = g_activeSlot;
                targetRange = g_activeRange;
                slotsCopy[targetSlot] = g_settings.slots[targetSlot];
                xSemaphoreGive(g_stateMutex);
            }

            memset(&fetchedChart, 0, sizeof(fetchedChart));
            const bool ok = g_finance.fetchDetailChart(slotsCopy[targetSlot], targetRange, fetchedChart);

            if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
                if (g_activeSlot == targetSlot && g_activeRange == targetRange) {
                    if (ok) {
                        g_detailChart = fetchedChart;
                    } else {
                        g_detailChart.loading = false;
                    }
                }
                xSemaphoreGive(g_stateMutex);
            }
            g_uiDirty = true;
            Serial.printf("[FINANCE] Detay grafik (%s %s): %s (stackMin=%u B, maxBlk=%u KB)\n",
                          slotsCopy[targetSlot].symbol,
                          chartRangeShortLabel(targetRange),
                          ok ? "OK" : "BASARISIZ",
                          static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
                          static_cast<unsigned>(ESP.getMaxAllocHeap() / 1024));
        }
    }
}

void buildStateJson(String &outJson) {
    JsonDocument doc;

    static AppSettings cfgCopy;
    static QuoteData quotesCopy[SLOT_COUNT];
    static ChartSeries detailCopy;
    static ActiveAlarmInfo alarmCopy;
    ViewMode modeCopy = ViewMode::DASHBOARD;
    uint8_t slotCopy = 0;
    ChartRange rangeCopy = ChartRange::RANGE_1W;

    if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
        cfgCopy = g_settings;
        memcpy(quotesCopy, g_quotes, sizeof(quotesCopy));
        detailCopy = g_detailChart;
        alarmCopy = g_activeAlarm;
        modeCopy = g_viewMode;
        slotCopy = g_activeSlot;
        rangeCopy = g_activeRange;
        xSemaphoreGive(g_stateMutex);
    }

    doc["viewMode"] = (modeCopy == ViewMode::DETAIL) ? "detail" : "dashboard";
    doc["activeSlot"] = slotCopy;
    doc["activeRange"] = static_cast<uint8_t>(rangeCopy);
    doc["ip"] = WiFi.localIP().toString();
    doc["rssi"] = WiFi.RSSI();
    doc["freeHeapKb"] = static_cast<uint32_t>(ESP.getFreeHeap() / 1024);
    doc["maxAllocKb"] = static_cast<uint32_t>(ESP.getMaxAllocHeap() / 1024);
    doc["uptimeSec"] = static_cast<uint32_t>(millis() / 1000);
    doc["refreshIntervalSec"] = cfgCopy.refreshIntervalSec;
    doc["soundMode"] = static_cast<uint8_t>(cfgCopy.soundMode);
    doc["soundVolume"] = cfgCopy.soundVolume;

    JsonArray slotsArr = doc["slots"].to<JsonArray>();
    JsonArray quotesArr = doc["quotes"].to<JsonArray>();
    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        JsonObject so = slotsArr.add<JsonObject>();
        so["symbol"] = cfgCopy.slots[i].symbol;
        so["label"] = cfgCopy.slots[i].label;
        so["shortLabel"] = cfgCopy.slots[i].shortLabel;
        so["currency"] = cfgCopy.slots[i].currency;
        so["alarmEnabled"] = cfgCopy.slots[i].alarm.enabled;
        so["alarmAbove"] = cfgCopy.slots[i].alarm.abovePrice;
        so["alarmBelow"] = cfgCopy.slots[i].alarm.belowPrice;

        JsonObject qo = quotesArr.add<JsonObject>();
        qo["valid"] = quotesCopy[i].valid;
        qo["price"] = quotesCopy[i].price;
        qo["dayChange"] = quotesCopy[i].dayChange;
        qo["dayChangePct"] = quotesCopy[i].dayChangePct;
        qo["weekChangePct"] = quotesCopy[i].weekChangePct;
        qo["currency"] = quotesCopy[i].currency;
        JsonArray sp = qo["spark"].to<JsonArray>();
        for (uint8_t k = 0; k < quotesCopy[i].sparkCount; ++k) {
            sp.add(quotesCopy[i].spark[k]);
        }
    }

    JsonObject dObj = doc["detail"].to<JsonObject>();
    dObj["valid"] = detailCopy.valid;
    dObj["loading"] = detailCopy.loading;
    dObj["symbol"] = detailCopy.symbol;
    dObj["label"] = detailCopy.label;
    dObj["currency"] = detailCopy.currency;
    dObj["range"] = static_cast<uint8_t>(detailCopy.range);
    dObj["price"] = detailCopy.price;
    dObj["dayChangePct"] = detailCopy.dayChangePct;
    dObj["periodChangePct"] = detailCopy.periodChangePct;
    dObj["periodMin"] = detailCopy.periodMin;
    dObj["periodMax"] = detailCopy.periodMax;
    JsonArray pts = dObj["points"].to<JsonArray>();
    for (uint8_t k = 0; k < detailCopy.pointCount; ++k) {
        pts.add(detailCopy.points[k]);
    }

    JsonObject aObj = doc["activeAlarm"].to<JsonObject>();
    aObj["active"] = alarmCopy.active;
    aObj["slotIndex"] = alarmCopy.slotIndex;
    aObj["direction"] = static_cast<uint8_t>(alarmCopy.direction);
    aObj["triggerPrice"] = alarmCopy.triggerPrice;
    aObj["targetPrice"] = alarmCopy.targetPrice;
    aObj["label"] = alarmCopy.label;
    aObj["symbol"] = alarmCopy.symbol;
    aObj["currency"] = alarmCopy.currency;

    outJson = "";
    outJson.reserve(2048);
    serializeJson(doc, outJson);
}

WebPortalHooks makePortalHooks() {
    WebPortalHooks hooks;

    hooks.getStateJson = [](String &outJson) { buildStateJson(outJson); };

    hooks.saveConfig = [](const AppSettings &newCfg, String &outError) -> bool {
        AppSettings merged;
        if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
            merged = g_settings;
            memcpy(merged.slots, newCfg.slots, sizeof(merged.slots));
            merged.refreshIntervalSec = newCfg.refreshIntervalSec;
            merged.soundMode = newCfg.soundMode;
            merged.soundVolume = newCfg.soundVolume;
            SettingsStore::sanitize(merged);

            if (!g_store.saveDashboardConfig(merged)) {
                xSemaphoreGive(g_stateMutex);
                outError = "NVS kayit hatasi";
                return false;
            }
            g_settings = merged;
            memset(g_quotes, 0, sizeof(g_quotes));
            memset(g_aboveTriggered, 0, sizeof(g_aboveTriggered));
            memset(g_belowTriggered, 0, sizeof(g_belowTriggered));
            memset(&g_activeAlarm, 0, sizeof(g_activeAlarm));
            g_alarmAudioCount = 0;
            g_lastSparkRefreshMs = 0;
            xSemaphoreGive(g_stateMutex);
        }

        g_audio.stop();
        if (g_viewMode == ViewMode::DETAIL) {
            openDetailView(g_activeSlot, g_activeRange, true);
        }
        triggerFinanceFetch(kNotifSpark);
        setToast("AYAR KAYDEDILDI");
        return true;
    };

    hooks.controlAction = [](const char *action, int slot, int range) -> bool {
        const uint8_t safeSlot = (slot >= 0 && slot < static_cast<int>(SLOT_COUNT))
                                     ? static_cast<uint8_t>(slot)
                                     : 0;
        const ChartRange safeRange = (range >= 0 && range <= 3)
                                         ? static_cast<ChartRange>(range)
                                         : ChartRange::RANGE_1W;

        if (strcmp(action, "dashboard") == 0) {
            openDashboardView();
            return true;
        }
        if (strcmp(action, "detail") == 0) {
            openDetailView(safeSlot, safeRange, false);
            return true;
        }
        if (strcmp(action, "range") == 0) {
            uint8_t curSlot = 0;
            if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
                curSlot = g_activeSlot;
                xSemaphoreGive(g_stateMutex);
            }
            openDetailView(curSlot, safeRange, false);
            return true;
        }
        if (strcmp(action, "refresh") == 0) {
            uint32_t bits = kNotifSpark;
            if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
                if (g_viewMode == ViewMode::DETAIL) {
                    bits |= kNotifDetail;
                }
                xSemaphoreGive(g_stateMutex);
            }
            triggerFinanceFetch(bits);
            setToast("YENILENIYOR");
            return true;
        }
        return false;
    };

    hooks.searchSymbols = [](const char *query, String &outJson) -> bool {
        SymbolSearchHit hits[6]{};
        size_t count = 0;
        const bool ok = g_finance.searchSymbols(query, hits, 6, count);
        JsonDocument doc;
        JsonArray arr = doc["hits"].to<JsonArray>();
        for (size_t i = 0; i < count; ++i) {
            JsonObject h = arr.add<JsonObject>();
            h["symbol"] = hits[i].symbol;
            h["shortName"] = hits[i].shortName;
            h["exchange"] = hits[i].exchange;
            h["type"] = hits[i].type;
        }
        outJson = "";
    outJson.reserve(2048);
    serializeJson(doc, outJson);
        return ok;
    };

    hooks.dismissAlarm = []() { dismissActiveAlarm(); };

    hooks.testSound = [](uint8_t mode, uint8_t dir, uint8_t vol) {
        const AlertSoundMode safeMode = (mode == static_cast<uint8_t>(AlertSoundMode::SILENT))
                                            ? AlertSoundMode::SILENT
                                            : AlertSoundMode::TURKISH_VOICE;
        const AlarmDirection safeDir = (dir == static_cast<uint8_t>(AlarmDirection::BELOW))
                                           ? AlarmDirection::BELOW
                                           : AlarmDirection::ABOVE;
        uint8_t safeVol = vol;
        if (safeVol < MIN_SOUND_VOLUME) safeVol = MIN_SOUND_VOLUME;
        if (safeVol > MAX_SOUND_VOLUME) safeVol = MAX_SOUND_VOLUME;
        g_audio.playTest(safeMode, safeDir, safeVol);
    };

    hooks.saveWifi = [](const char *ssid, const char *pass) -> bool {
        return g_store.saveWifi(ssid, pass);
    };

    hooks.resetWifi = []() { g_store.clearWifi(); };

    return hooks;
}

void performWifiResetReboot() {
    Serial.println("[WIFI] Touch 10 sn basili tutuldu - Wi-Fi sifirlaniyor...");
    g_audio.stop();
    g_store.clearWifi();
    g_display->showMessage("Wi-Fi Sifirlandi", "Kurulum aciliyor");
    delay(1200);
    ESP.restart();
}

void handleNextScreenAction() {
    bool alarmActive = false;
    ViewMode curMode = ViewMode::DASHBOARD;
    uint8_t curSlot = 0;
    ChartRange curRange = ChartRange::RANGE_1W;

    if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
        alarmActive = g_activeAlarm.active;
        curMode = g_viewMode;
        curSlot = g_activeSlot;
        curRange = g_activeRange;
        xSemaphoreGive(g_stateMutex);
    }

    if (alarmActive) {
        dismissActiveAlarm();
        return;
    }

    if (curMode == ViewMode::DASHBOARD) {
        openDetailView(0, curRange, false);
    } else if (curSlot + 1 < SLOT_COUNT) {
        openDetailView(static_cast<uint8_t>(curSlot + 1), curRange, false);
    } else {
        openDashboardView();
    }
}

void pollTouchButton(bool allowShortPress) {
    static int lastRaw = LOW;
    static int stable = LOW;
    static uint32_t lastDebounceMs = 0;
    static uint32_t pressStartMs = 0;
    static uint32_t lastTriggerMs = 0;
    static bool longHandled = false;
    static bool countdownShown = false;
    static uint8_t lastRemainSec = 0;

    const uint32_t now = millis();
    const int reading = digitalRead(PIN_TOUCH_BTN);
    if (reading != lastRaw) {
        lastDebounceMs = now;
        lastRaw = reading;
    }

    if ((now - lastDebounceMs) >= TOUCH_DEBOUNCE_MS && reading != stable) {
        stable = reading;
        if (stable == HIGH) {
            pressStartMs = now;
            longHandled = false;
            countdownShown = false;
            lastRemainSec = 0;
        } else {
            if (countdownShown) {
                countdownShown = false;
                if (g_webPortal.isApMode()) {
                    g_display->showApSetup(AP_SSID, WiFi.softAPIP().toString().c_str());
                } else {
                    g_uiDirty = true;
                }
            } else if (!longHandled && allowShortPress && (now - lastTriggerMs) >= TOUCH_COOLDOWN_MS) {
                lastTriggerMs = now;
                Serial.println("[TOUCH] Dokunmatik algilandi -> sonraki ekran");
                handleNextScreenAction();
            }
        }
    }

    if (stable == HIGH && !longHandled) {
        const uint32_t heldMs = now - pressStartMs;
        if (heldMs >= TOUCH_LONG_PRESS_RESET_MS) {
            longHandled = true;
            countdownShown = false;
            performWifiResetReboot();
        } else if (heldMs >= TOUCH_RESET_PREVIEW_MS) {
            const uint8_t remainSec =
                static_cast<uint8_t>((TOUCH_LONG_PRESS_RESET_MS - heldMs + 999UL) / 1000UL);
            if (!countdownShown || remainSec != lastRemainSec) {
                countdownShown = true;
                lastRemainSec = remainSec;
                char msg[24];
                snprintf(msg, sizeof(msg), "%u sn basili tut", static_cast<unsigned>(remainSec));
                g_display->showMessage("Wi-Fi Sifirlaniyor", msg);
            }
        }
    }
}

void renderActiveScreen(uint32_t now) {
    if (g_toast[0] != '\0' && static_cast<int32_t>(now - g_toastUntilMs) >= 0) {
        g_toast[0] = '\0';
    }

    const bool blinkOn = ((now / 500) % 2) == 0;
    ViewMode mode = ViewMode::DASHBOARD;
    static DashboardViewModel dashVm;
    static DetailViewModel detailVm;
    static ActiveAlarmInfo alarmCopy;

    if (xSemaphoreTake(g_stateMutex, portMAX_DELAY) == pdTRUE) {
        alarmCopy = g_activeAlarm;
        mode = g_viewMode;
        const uint8_t armedCount = countArmedAlarms(g_settings);

        if (!alarmCopy.active) {
            if (mode == ViewMode::DASHBOARD) {
                memset(&dashVm, 0, sizeof(dashVm));
                memcpy(dashVm.slots, g_settings.slots, sizeof(dashVm.slots));
                memcpy(dashVm.quotes, g_quotes, sizeof(dashVm.quotes));
                dashVm.refreshing = g_refreshing;
                dashVm.wifiConnected = (WiFi.status() == WL_CONNECTED);
                dashVm.armedAlarmCount = armedCount;
                dashVm.blinkOn = blinkOn;
                strlcpy(dashVm.toast, g_toast, sizeof(dashVm.toast));
            } else {
                memset(&detailVm, 0, sizeof(detailVm));
                detailVm.slotIndex = g_activeSlot;
                detailVm.chart = g_detailChart;
                detailVm.armedAlarmCount = armedCount;
                detailVm.blinkOn = blinkOn;
                strlcpy(detailVm.toast, g_toast, sizeof(detailVm.toast));
            }
        }
        xSemaphoreGive(g_stateMutex);
    }

    if (alarmCopy.active) {
        g_display->renderAlarm(alarmCopy, blinkOn);
    } else if (mode == ViewMode::DASHBOARD) {
        g_display->renderDashboard(dashVm);
    } else {
        g_display->renderDetail(detailVm);
    }
}

bool connectSavedWifi(const AppSettings &settings) {
    if (settings.wifiSsid[0] == '\0') {
        return false;
    }

    static bool wifiEventRegistered = false;
    if (!wifiEventRegistered) {
        wifiEventRegistered = true;
        WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
            if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
                Serial.println("[WIFI] AP baglantisi kuruldu, IP bekleniyor...");
            } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
                Serial.printf("[WIFI] IP alindi: %s\n", WiFi.localIP().toString().c_str());
                g_wifiGotIpPending = true;
            } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
                g_lastWifiDisconnectReason = info.wifi_sta_disconnected.reason;
                Serial.printf("[WIFI] Baglanti kesildi, neden=%u\n", g_lastWifiDisconnectReason);
            }
        });
    }

    Serial.printf("[WIFI] Baglaniliyor: %s (sifre_uzunluk=%u)\n",
                  settings.wifiSsid,
                  static_cast<unsigned>(strlen(settings.wifiPass)));
    g_display->showMessage("Wi-Fi Baglaniyor", settings.wifiSsid);

    g_lastWifiDisconnectReason = 0;
    WiFi.persistent(false);
    WiFi.disconnect(true, true);
    delay(100);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(false);
    WiFi.setHostname(MDNS_HOSTNAME);
    WiFi.setTxPower(static_cast<wifi_power_t>(WIFI_TX_POWER_LEVEL));

    for (int attempt = 1; attempt <= 2; ++attempt) {
        WiFi.begin(settings.wifiSsid, settings.wifiPass);
        WiFi.setTxPower(static_cast<wifi_power_t>(WIFI_TX_POWER_LEVEL));

        const uint32_t startMs = millis();
        while (WiFi.status() != WL_CONNECTED && (millis() - startMs) < WIFI_CONNECT_TIMEOUT_MS) {
            if (digitalRead(PIN_TOUCH_BTN) == HIGH) {
                uint32_t held = 0;
                while (digitalRead(PIN_TOUCH_BTN) == HIGH && held < TOUCH_LONG_PRESS_RESET_MS) {
                    delay(50);
                    held += 50;
                }
                if (held >= TOUCH_LONG_PRESS_RESET_MS) {
                    performWifiResetReboot();
                }
            }
            delay(200);
        }

        if (WiFi.status() == WL_CONNECTED) {
            Serial.printf("[WIFI] Baglandi! IP=%s RSSI=%d\n",
                          WiFi.localIP().toString().c_str(), WiFi.RSSI());
            return true;
        }

        if (attempt < 2) {
            Serial.printf("[WIFI] %d. deneme zaman asimi (status=%d, neden=%u), tekrar deneniyor...\n",
                          attempt,
                          static_cast<int>(WiFi.status()),
                          static_cast<unsigned>(g_lastWifiDisconnectReason));
            WiFi.disconnect(false, false);
            delay(300);
        }
    }

    Serial.printf("[WIFI] Baglanti zaman asimi (status=%d, neden=%u), AP kurulum moduna geciliyor.\n",
                  static_cast<int>(WiFi.status()),
                  static_cast<unsigned>(g_lastWifiDisconnectReason));
    return false;
}

}  // namespace

void initLoopWatchdog() {
    esp_task_wdt_config_t wdtCfg = {
        .timeout_ms = TASK_WDT_TIMEOUT_MS,
        .idle_core_mask = 0,
        .trigger_panic = true,
    };
    if (esp_task_wdt_reconfigure(&wdtCfg) == ESP_ERR_INVALID_STATE) {
        esp_task_wdt_init(&wdtCfg);
    }
    esp_task_wdt_add(nullptr);
}

void setup() {
    Serial.begin(115200);
    delay(400);
    const esp_reset_reason_t resetReason = esp_reset_reason();
    Serial.printf("[SYS] Reset nedeni: %s (%d), Heap=%u KB, MaxBlk=%u KB\n",
                  resetReasonName(resetReason),
                  static_cast<int>(resetReason),
                  static_cast<unsigned>(ESP.getFreeHeap() / 1024),
                  static_cast<unsigned>(ESP.getMaxAllocHeap() / 1024));

    g_stateMutex = xSemaphoreCreateMutex();
    if (g_stateMutex == nullptr) {
        while (true) {
            delay(1000);
        }
    }

    if (!g_display->begin()) {
        Serial.printf("[UYARI] SSD1306 OLED bulunamadi (SDA=%d, SCL=%d).\n",
                      PIN_OLED_SDA, PIN_OLED_SCL);
    } else {
        g_display->showSplash("", "buildtrace.dev");
        delay(1800);
    }

    if (!g_audio.begin()) {
        Serial.println("[UYARI] MAX98357A I2S ses cikisi baslatilamadi.");
    }

    pinMode(PIN_TOUCH_BTN, INPUT_PULLDOWN);
    g_store.load(g_settings);

    const WebPortalHooks hooks = makePortalHooks();
    if (!connectSavedWifi(g_settings)) {
        g_webPortal.beginAp(AP_SSID, hooks);
        g_display->showApSetup(AP_SSID, WiFi.softAPIP().toString().c_str());
        initLoopWatchdog();
        return;
    }

    g_finance.begin();
    g_webPortal.beginSta(MDNS_HOSTNAME, hooks);
    g_display->showMessage("Wi-Fi Baglandi", "finans.local");
    delay(1500);

    xTaskCreate(financeTask, "FinanceTask", 8192, nullptr, 1, &g_financeTaskHandle);
    triggerFinanceFetch(kNotifSpark);
    g_uiDirty = true;
    initLoopWatchdog();
}

void loop() {
    esp_task_wdt_reset();
    g_webPortal.handleClient();

    if (g_webPortal.isApMode()) {
        pollTouchButton(false);
        delay(20);
        return;
    }

    pollTouchButton(true);

    const uint32_t now = millis();

    if (g_wifiGotIpPending) {
        g_wifiGotIpPending = false;
        WiFi.setSleep(false);
        WiFi.setTxPower(static_cast<wifi_power_t>(WIFI_TX_POWER_LEVEL));
        g_webPortal.refreshMdns(true);
    }

    static uint32_t lastWifiCheckMs = 0;
    static uint32_t lastMdnsRefreshMs = 0;
    if (WiFi.status() != WL_CONNECTED) {
        if (lastWifiCheckMs == 0 || (now - lastWifiCheckMs) >= WIFI_RECONNECT_CHECK_MS) {
            lastWifiCheckMs = now;
            Serial.println("[WIFI] Baglanti koptu, yeniden baglaniliyor...");
            WiFi.disconnect(false, false);
            WiFi.begin(g_settings.wifiSsid, g_settings.wifiPass);
            WiFi.setTxPower(static_cast<wifi_power_t>(WIFI_TX_POWER_LEVEL));
        }
    } else {
        lastWifiCheckMs = 0;
        if ((now - lastMdnsRefreshMs) >= MDNS_REFRESH_INTERVAL_MS) {
            lastMdnsRefreshMs = now;
            g_webPortal.refreshMdns(false);
        }
    }

    // Repeat alarm audio up to ALARM_MAX_AUDIO_REPEATS times if not dismissed
    bool shouldRepeat = false;
    bool alarmOrToastActive = (g_toast[0] != '\0');
    bool refreshStuck = false;
    char repSym[24] = "";
    char repLbl[12] = "";
    AlarmDirection repDir = AlarmDirection::NONE;
    AlertSoundMode repMode = AlertSoundMode::TURKISH_VOICE;
    uint8_t repVol = DEFAULT_SOUND_VOLUME;

    if (xSemaphoreTake(g_stateMutex, 0) == pdTRUE) {
        if (g_refreshing && (now - g_refreshStartedMs) >= FINANCE_STUCK_TIMEOUT_MS) {
            refreshStuck = true;
        }
        if (g_activeAlarm.active) {
            alarmOrToastActive = true;
        }
        if (g_activeAlarm.active && g_alarmAudioCount < ALARM_MAX_AUDIO_REPEATS &&
            (now - g_lastAlarmAudioMs) >= ALARM_REPEAT_INTERVAL_MS && !g_audio.isPlaying()) {
            shouldRepeat = true;
            ++g_alarmAudioCount;
            g_lastAlarmAudioMs = now;
            strlcpy(repSym, g_activeAlarm.symbol, sizeof(repSym));
            strlcpy(repLbl, g_activeAlarm.label, sizeof(repLbl));
            repDir = g_activeAlarm.direction;
            repMode = g_settings.soundMode;
            repVol = g_settings.soundVolume;
        }
        xSemaphoreGive(g_stateMutex);
    }

    if (refreshStuck) {
        Serial.println("[WDT] FinanceTask takili kaldi, yeniden baslatiliyor...");
        Serial.flush();
        delay(100);
        ESP.restart();
    }

    if (shouldRepeat) {
        g_audio.playAlarm(repSym, repLbl, repDir, repMode, repVol);
    }

    const uint32_t uiPeriodMs = alarmOrToastActive ? UI_ACTIVE_REFRESH_MS : UI_IDLE_REFRESH_MS;
    if (g_uiDirty || (now - g_lastUiDrawMs) >= uiPeriodMs) {
        g_uiDirty = false;
        g_lastUiDrawMs = now;
        renderActiveScreen(now);
    }

    delay(15);
}
