#include "finance_client.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <vector>

#include "config.h"

namespace {

constexpr const char *kYahooHostPrimary = "https://query1.finance.yahoo.com";
constexpr const char *kYahooHostBackup = "https://query2.finance.yahoo.com";
constexpr const char *kSymbolGoldOz = "GC=F";
constexpr const char *kSymbolUsdTry = "USDTRY=X";

struct RawSparkSeries {
    bool valid = false;
    float price = 0.0f;
    float dayChange = 0.0f;
    float dayChangePct = 0.0f;
    float chartPrevClose = 0.0f;
    std::vector<int64_t> timestamps;
    std::vector<float> closes;
};

String urlEncode(const char *src, bool keepSymbolChars) {
    String out;
    if (!src) {
        return out;
    }
    const char *hex = "0123456789ABCDEF";
    for (size_t i = 0; src[i] != '\0'; ++i) {
        const unsigned char c = static_cast<unsigned char>(src[i]);
        const bool isUnreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                  (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        const bool isAllowedSym = keepSymbolChars && (c == '=' || c == ',');
        if (isUnreserved || isAllowedSym) {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

void downsampleSeries(const std::vector<float> &src, float *dst, size_t maxPts, uint8_t &outCount) {
    if (src.empty() || maxPts == 0) {
        outCount = 0;
        return;
    }
    const size_t n = src.size();
    if (n <= maxPts) {
        for (size_t i = 0; i < n; ++i) {
            dst[i] = src[i];
        }
        outCount = static_cast<uint8_t>(n);
        return;
    }
    if (maxPts == 1) {
        dst[0] = src.back();
        outCount = 1;
        return;
    }
    for (size_t i = 0; i < maxPts; ++i) {
        const size_t idx = (i * (n - 1)) / (maxPts - 1);
        dst[i] = src[idx];
    }
    outCount = static_cast<uint8_t>(maxPts);
}

void computeMinMax(const float *pts, uint8_t count, float &outMin, float &outMax) {
    if (count == 0) {
        outMin = 0.0f;
        outMax = 0.0f;
        return;
    }
    outMin = pts[0];
    outMax = pts[0];
    for (uint8_t i = 1; i < count; ++i) {
        if (pts[i] < outMin) {
            outMin = pts[i];
        }
        if (pts[i] > outMax) {
            outMax = pts[i];
        }
    }
}

JsonVariantConst findSparkNode(JsonObjectConst root, const char *symbol) {
    if (root.isNull() || symbol == nullptr || symbol[0] == '\0') {
        return JsonVariantConst();
    }
    JsonVariantConst exact = root[symbol];
    if (!exact.isNull()) {
        return exact;
    }
    for (JsonPairConst kv : root) {
        if (strcasecmp(kv.key().c_str(), symbol) == 0) {
            return kv.value();
        }
    }
    return JsonVariantConst();
}

void extractSparkSeries(JsonVariantConst node, RawSparkSeries &out) {
    out = RawSparkSeries{};
    if (node.isNull()) {
        return;
    }
    out.price = node["fulldayPrice"] | 0.0f;
    out.dayChange = node["fulldayChange"] | 0.0f;
    out.dayChangePct = node["fulldayChangePercent"] | 0.0f;
    out.chartPrevClose = node["chartPreviousClose"] | 0.0f;

    JsonArrayConst tsArr = node["timestamp"].as<JsonArrayConst>();
    JsonArrayConst closeArr = node["close"].as<JsonArrayConst>();
    if (!closeArr.isNull()) {
        const size_t n = closeArr.size();
        out.timestamps.reserve(n);
        out.closes.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            if (closeArr[i].isNull()) {
                continue;
            }
            const float c = closeArr[i].as<float>();
            if (!isfinite(c) || c <= 0.0f) {
                continue;
            }
            const int64_t ts = (!tsArr.isNull() && i < tsArr.size()) ? tsArr[i].as<int64_t>() : static_cast<int64_t>(i);
            out.timestamps.push_back(ts);
            out.closes.push_back(c);
        }
    }

    if (out.price <= 0.0f && !out.closes.empty()) {
        out.price = out.closes.back();
    }
    out.valid = (out.price > 0.0f);
}

void sparkToQuote(const RawSparkSeries &spark, const char *currency, QuoteData &out) {
    memset(&out, 0, sizeof(out));
    if (!spark.valid) {
        return;
    }
    out.valid = true;
    out.price = spark.price;
    out.dayChange = spark.dayChange;
    out.dayChangePct = spark.dayChangePct;
    out.updatedAtMs = millis();
    strlcpy(out.currency, (currency && currency[0]) ? currency : "USD", sizeof(out.currency));

    downsampleSeries(spark.closes, out.spark, MAX_SPARK_POINTS, out.sparkCount);
    const float base = (out.sparkCount >= 2) ? out.spark[0] : spark.chartPrevClose;
    if (base > 0.0f) {
        out.weekChangePct = ((out.price - base) / base) * 100.0f;
    }
}

void alignGramGoldSeries(
    const std::vector<int64_t> &goldTs,
    const std::vector<float> &goldVal,
    const std::vector<int64_t> &usdTs,
    const std::vector<float> &usdVal,
    std::vector<float> &outGram
) {
    outGram.clear();
    if (goldVal.empty() || usdVal.empty()) {
        return;
    }

    const bool useTimestamps =
        (goldTs.size() == goldVal.size()) && (usdTs.size() == usdVal.size()) &&
        !goldTs.empty() && !usdTs.empty() && (goldTs[0] > 1000000LL) && (usdTs[0] > 1000000LL);

    if (!useTimestamps) {
        const size_t n = (goldVal.size() < usdVal.size()) ? goldVal.size() : usdVal.size();
        outGram.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            outGram.push_back((goldVal[i] * usdVal[i]) / TROY_OUNCE_GRAMS);
        }
        return;
    }

    outGram.reserve(goldVal.size());
    size_t uIdx = 0;
    for (size_t g = 0; g < goldVal.size(); ++g) {
        const int64_t gTime = goldTs[g];
        while (uIdx + 1 < usdTs.size() && usdTs[uIdx + 1] <= gTime) {
            ++uIdx;
        }
        outGram.push_back((goldVal[g] * usdVal[uIdx]) / TROY_OUNCE_GRAMS);
    }
}

}  // namespace

FinanceClient::FinanceClient() : netMutex_(nullptr) {}

bool FinanceClient::begin() {
    if (netMutex_ == nullptr) {
        netMutex_ = xSemaphoreCreateMutex();
    }
    return netMutex_ != nullptr;
}

bool FinanceClient::performGetJson(
    const String &url, int &outHttpCode, JsonDocument &doc, const JsonDocument *filter
) {
    outHttpCode = 0;
    doc.clear();

    if (ESP.getMaxAllocHeap() < MIN_TLS_CONTIG_HEAP_BYTES) {
        Serial.printf("[FINANCE] Yetersiz bitisik heap: %u B (min %u B)\n",
                      static_cast<unsigned>(ESP.getMaxAllocHeap()),
                      static_cast<unsigned>(MIN_TLS_CONTIG_HEAP_BYTES));
        return false;
    }

    constexpr int kMaxBodyBytes = 16384;
    constexpr uint32_t kTotalReadTimeoutMs = 10000;
    constexpr uint32_t kIdleReadTimeoutMs = 3500;

    WiFiClientSecure client;
    client.setInsecure();
    client.setHandshakeTimeout(6);
    client.setTimeout(5);

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(5000);
    http.setTimeout(5000);
    http.setReuse(false);

    if (!http.begin(client, url)) {
        client.stop();
        return false;
    }

    http.setUserAgent("Mozilla/5.0");
    http.addHeader("Accept", "application/json");
    http.addHeader("Accept-Encoding", "identity");

    outHttpCode = http.GET();
    String body;
    bool readTimedOut = false;
    bool bodyTooLarge = false;
    int remaining = -1;

    if (outHttpCode == HTTP_CODE_OK) {
        const int contentLen = http.getSize();
        if (contentLen > kMaxBodyBytes) {
            Serial.printf("[FINANCE] Yanit cok buyuk: %d B\n", contentLen);
            bodyTooLarge = true;
        } else {
            if (contentLen > 0) {
                body.reserve(static_cast<size_t>(contentLen) + 16);
                remaining = contentLen;
            }
            Stream *stream = http.getStreamPtr();
            uint8_t chunkBuf[512];
            const uint32_t readStartMs = millis();
            uint32_t lastDataMs = readStartMs;

            while (stream != nullptr) {
                const int avail = stream->available();
                if (avail > 0) {
                    size_t toRead = static_cast<size_t>(avail);
                    if (toRead > sizeof(chunkBuf)) {
                        toRead = sizeof(chunkBuf);
                    }
                    if (remaining > 0 && static_cast<int>(toRead) > remaining) {
                        toRead = static_cast<size_t>(remaining);
                    }
                    const size_t got = stream->readBytes(chunkBuf, toRead);
                    if (got > 0) {
                        if (body.length() + got > static_cast<size_t>(kMaxBodyBytes)) {
                            bodyTooLarge = true;
                            break;
                        }
                        body.concat(reinterpret_cast<const char *>(chunkBuf), got);
                        if (remaining > 0) {
                            remaining -= static_cast<int>(got);
                        }
                        lastDataMs = millis();
                    }
                    vTaskDelay(1);
                    if (remaining == 0) {
                        break;
                    }
                    continue;
                }

                if (remaining == 0 || !http.connected()) {
                    break;
                }
                const uint32_t now = millis();
                if ((now - readStartMs) >= kTotalReadTimeoutMs ||
                    (now - lastDataMs) >= kIdleReadTimeoutMs) {
                    readTimedOut = true;
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(10));
            }
        }
    }
    http.end();
    client.stop();

    if (readTimedOut || (remaining > 0)) {
        Serial.printf("[FINANCE] Govde okuma zaman asimi/eksik (len=%u, rem=%d)\n",
                      static_cast<unsigned>(body.length()), remaining);
        return false;
    }
    if (bodyTooLarge || outHttpCode != HTTP_CODE_OK || body.isEmpty() ||
        body.length() > static_cast<size_t>(kMaxBodyBytes)) {
        return false;
    }

    DeserializationError err;
    if (filter != nullptr) {
        err = deserializeJson(doc, body, DeserializationOption::Filter(*filter));
    } else {
        err = deserializeJson(doc, body);
    }
    body = String();

    if (err) {
        Serial.printf("[FINANCE] JSON hatasi: %s (heap=%u, maxBlk=%u)\n",
                      err.c_str(),
                      static_cast<unsigned>(ESP.getFreeHeap()),
                      static_cast<unsigned>(ESP.getMaxAllocHeap()));
        return false;
    }
    return true;
}

bool FinanceClient::httpGetJsonDoc(
    const String &pathAndQuery, JsonDocument &doc, const JsonDocument *filter
) {
    if (WiFi.status() != WL_CONNECTED) {
        return false;
    }
    if (netMutex_ != nullptr && xSemaphoreTake(netMutex_, pdMS_TO_TICKS(6000)) != pdTRUE) {
        Serial.println("[FINANCE] Ag kilidi mesgul, istek atlandi.");
        return false;
    }

    int code = 0;
    bool ok = performGetJson(String(kYahooHostPrimary) + pathAndQuery, code, doc, filter);
    if (!ok && code != 400 && code != 404 && WiFi.status() == WL_CONNECTED) {
        vTaskDelay(pdMS_TO_TICKS(20));
        Serial.printf("[FINANCE] query1 basarisiz (kod=%d), query2 deneniyor...\n", code);
        ok = performGetJson(String(kYahooHostBackup) + pathAndQuery, code, doc, filter);
    }

    if (!ok) {
        Serial.printf("[FINANCE] HTTP/JSON hatasi kod=%d path=%s\n", code, pathAndQuery.c_str());
    }

    if (netMutex_ != nullptr) {
        xSemaphoreGive(netMutex_);
    }
    return ok;
}

bool FinanceClient::fetchDashboardSpark(const InstrumentSlot slots[SLOT_COUNT], QuoteData outQuotes[SLOT_COUNT]) {
    if (WiFi.status() != WL_CONNECTED) {
        return false;
    }

    char uniqueSymbols[SLOT_COUNT + 2][24]{};
    size_t uniqueCount = 0;
    auto addUnique = [&](const char *sym) {
        if (!sym || sym[0] == '\0' || uniqueCount >= (SLOT_COUNT + 2)) {
            return;
        }
        for (size_t i = 0; i < uniqueCount; ++i) {
            if (strcmp(uniqueSymbols[i], sym) == 0) {
                return;
            }
        }
        strlcpy(uniqueSymbols[uniqueCount++], sym, sizeof(uniqueSymbols[0]));
    };

    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        if (strcmp(slots[i].symbol, SYNTH_GRAM_GOLD_SYMBOL) == 0) {
            addUnique(kSymbolGoldOz);
            addUnique(kSymbolUsdTry);
        } else {
            addUnique(slots[i].symbol);
        }
    }

    if (uniqueCount == 0) {
        return false;
    }

    String joined;
    joined.reserve(128);
    for (size_t i = 0; i < uniqueCount; ++i) {
        if (i > 0) {
            joined += ',';
        }
        joined += urlEncode(uniqueSymbols[i], true);
    }

    const String path = "/v8/finance/spark?symbols=" + joined + "&range=5d&interval=1d";
    JsonDocument doc;
    if (!httpGetJsonDoc(path, doc)) {
        return false;
    }

    JsonObjectConst root = doc.as<JsonObjectConst>();
    bool anyOk = false;
    RawSparkSeries goldSeries;
    RawSparkSeries usdSeries;
    bool synthFetched = false;

    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        if (strcmp(slots[i].symbol, SYNTH_GRAM_GOLD_SYMBOL) == 0) {
            if (!synthFetched) {
                extractSparkSeries(findSparkNode(root, kSymbolGoldOz), goldSeries);
                extractSparkSeries(findSparkNode(root, kSymbolUsdTry), usdSeries);
                synthFetched = true;
            }

            QuoteData q{};
            if (goldSeries.valid && usdSeries.valid) {
                q.valid = true;
                q.price = (goldSeries.price * usdSeries.price) / TROY_OUNCE_GRAMS;
                const float goldPrevDay = goldSeries.price - goldSeries.dayChange;
                const float usdPrevDay = usdSeries.price - usdSeries.dayChange;
                const float gramPrevDay = (goldPrevDay * usdPrevDay) / TROY_OUNCE_GRAMS;
                q.dayChange = q.price - gramPrevDay;
                q.dayChangePct = (gramPrevDay > 0.0f) ? (q.dayChange / gramPrevDay) * 100.0f : 0.0f;
                q.updatedAtMs = millis();
                strlcpy(q.currency, "TRY", sizeof(q.currency));

                std::vector<float> gramSpark;
                alignGramGoldSeries(goldSeries.timestamps, goldSeries.closes,
                                    usdSeries.timestamps, usdSeries.closes, gramSpark);
                downsampleSeries(gramSpark, q.spark, MAX_SPARK_POINTS, q.sparkCount);
                const float weekBase = (q.sparkCount >= 2) ? q.spark[0]
                                                           : ((goldSeries.chartPrevClose * usdSeries.chartPrevClose) / TROY_OUNCE_GRAMS);
                if (weekBase > 0.0f) {
                    q.weekChangePct = ((q.price - weekBase) / weekBase) * 100.0f;
                }
                anyOk = true;
            }
            outQuotes[i] = q;
        } else {
            RawSparkSeries raw;
            extractSparkSeries(findSparkNode(root, slots[i].symbol), raw);
            if (raw.valid) {
                sparkToQuote(raw, slots[i].currency, outQuotes[i]);
                anyOk = true;
            } else {
                memset(&outQuotes[i], 0, sizeof(outQuotes[i]));
                Serial.printf("[FINANCE] Spark verisi bulunamadi: %s\n", slots[i].symbol);
            }
        }
    }

    return anyOk;
}

bool FinanceClient::fetchDetailChart(const InstrumentSlot &slot, ChartRange range, ChartSeries &outSeries) {
    memset(&outSeries, 0, sizeof(outSeries));
    outSeries.range = range;
    strlcpy(outSeries.symbol, slot.symbol, sizeof(outSeries.symbol));
    strlcpy(outSeries.label, slot.label, sizeof(outSeries.label));
    strlcpy(outSeries.currency, slot.currency, sizeof(outSeries.currency));

    const char *rangeStr = nullptr;
    const char *intervalStr = nullptr;
    chartRangeYahooParams(range, rangeStr, intervalStr);

    if (strcmp(slot.symbol, SYNTH_GRAM_GOLD_SYMBOL) == 0) {
        const String joined = urlEncode(kSymbolGoldOz, true) + "," + urlEncode(kSymbolUsdTry, true);
        const String path = "/v8/finance/spark?symbols=" + joined +
                            "&range=" + rangeStr + "&interval=" + intervalStr;
        JsonDocument doc;
        if (!httpGetJsonDoc(path, doc)) {
            return false;
        }

        JsonObjectConst root = doc.as<JsonObjectConst>();
        RawSparkSeries goldSeries;
        RawSparkSeries usdSeries;
        extractSparkSeries(findSparkNode(root, kSymbolGoldOz), goldSeries);
        extractSparkSeries(findSparkNode(root, kSymbolUsdTry), usdSeries);
        if (!goldSeries.valid || !usdSeries.valid) {
            return false;
        }

        std::vector<float> gramPoints;
        alignGramGoldSeries(goldSeries.timestamps, goldSeries.closes,
                            usdSeries.timestamps, usdSeries.closes, gramPoints);
        if (gramPoints.empty()) {
            return false;
        }

        outSeries.price = (goldSeries.price * usdSeries.price) / TROY_OUNCE_GRAMS;
        const float goldPrevDay = goldSeries.price - goldSeries.dayChange;
        const float usdPrevDay = usdSeries.price - usdSeries.dayChange;
        const float gramPrevDay = (goldPrevDay * usdPrevDay) / TROY_OUNCE_GRAMS;
        outSeries.dayChangePct = (gramPrevDay > 0.0f) ? ((outSeries.price - gramPrevDay) / gramPrevDay) * 100.0f : 0.0f;
        outSeries.prevClose = (goldSeries.chartPrevClose > 0.0f && usdSeries.chartPrevClose > 0.0f)
                                  ? (goldSeries.chartPrevClose * usdSeries.chartPrevClose) / TROY_OUNCE_GRAMS
                                  : gramPoints.front();

        downsampleSeries(gramPoints, outSeries.points, MAX_CHART_POINTS, outSeries.pointCount);
        computeMinMax(outSeries.points, outSeries.pointCount, outSeries.periodMin, outSeries.periodMax);
        outSeries.dayHigh = outSeries.periodMax;
        outSeries.dayLow = outSeries.periodMin;

        const float base = (outSeries.prevClose > 0.0f) ? outSeries.prevClose : outSeries.points[0];
        if (base > 0.0f) {
            outSeries.periodChangePct = ((outSeries.price - base) / base) * 100.0f;
        }
        strlcpy(outSeries.currency, "TRY", sizeof(outSeries.currency));
        outSeries.updatedAtMs = millis();
        outSeries.valid = (outSeries.pointCount > 0);
        return outSeries.valid;
    }

    const String path = "/v8/finance/spark?symbols=" + urlEncode(slot.symbol, true) +
                        "&range=" + rangeStr + "&interval=" + intervalStr;
    JsonDocument doc;
    if (!httpGetJsonDoc(path, doc)) {
        return false;
    }

    RawSparkSeries raw;
    extractSparkSeries(findSparkNode(doc.as<JsonObjectConst>(), slot.symbol), raw);
    if (!raw.valid || raw.closes.empty()) {
        return false;
    }

    outSeries.price = raw.price;
    outSeries.dayChangePct = raw.dayChangePct;
    outSeries.prevClose = (raw.chartPrevClose > 0.0f) ? raw.chartPrevClose : raw.closes.front();

    downsampleSeries(raw.closes, outSeries.points, MAX_CHART_POINTS, outSeries.pointCount);
    computeMinMax(outSeries.points, outSeries.pointCount, outSeries.periodMin, outSeries.periodMax);
    outSeries.dayHigh = outSeries.periodMax;
    outSeries.dayLow = outSeries.periodMin;
    const float base = (outSeries.prevClose > 0.0f) ? outSeries.prevClose : outSeries.points[0];
    if (base > 0.0f) {
        outSeries.periodChangePct = ((outSeries.price - base) / base) * 100.0f;
    }
    outSeries.updatedAtMs = millis();
    outSeries.valid = (outSeries.pointCount > 0);
    return outSeries.valid;
}

bool FinanceClient::searchSymbols(const char *query, SymbolSearchHit *outHits, size_t maxHits, size_t &outCount) {
    outCount = 0;
    if (!query || query[0] == '\0' || outHits == nullptr || maxHits == 0) {
        return false;
    }

    const String path = "/v1/finance/search?q=" + urlEncode(query, false) + "&quotesCount=6&newsCount=0";

    JsonDocument filter;
    JsonObject qf = filter["quotes"][0].to<JsonObject>();
    qf["symbol"] = true;
    qf["shortname"] = true;
    qf["exchDisp"] = true;
    qf["typeDisp"] = true;

    JsonDocument doc;
    if (!httpGetJsonDoc(path, doc, &filter)) {
        return false;
    }

    JsonArrayConst quotes = doc["quotes"].as<JsonArrayConst>();
    if (quotes.isNull()) {
        return true;
    }

    for (JsonObjectConst q : quotes) {
        if (outCount >= maxHits) {
            break;
        }
        const char *sym = q["symbol"] | "";
        if (sym[0] == '\0') {
            continue;
        }
        SymbolSearchHit &hit = outHits[outCount++];
        memset(&hit, 0, sizeof(hit));
        strlcpy(hit.symbol, sym, sizeof(hit.symbol));
        strlcpy(hit.shortName, q["shortname"] | sym, sizeof(hit.shortName));
        strlcpy(hit.exchange, q["exchDisp"] | "", sizeof(hit.exchange));
        strlcpy(hit.type, q["typeDisp"] | "", sizeof(hit.type));
    }
    return true;
}
