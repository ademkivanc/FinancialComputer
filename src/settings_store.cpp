#include "settings_store.h"

#include <Arduino.h>
#include <Preferences.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

namespace {

constexpr const char *kNvsNamespace = "fincomp";

void copyTrimmedAscii(char *dst, size_t dstSize, const char *src) {
    if (dst == nullptr || dstSize == 0) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }

    while (*src != '\0' && isspace(static_cast<unsigned char>(*src))) {
        ++src;
    }

    size_t outIdx = 0;
    while (src[outIdx] != '\0' && outIdx + 1 < dstSize) {
        const unsigned char c = static_cast<unsigned char>(src[outIdx]);
        dst[outIdx] = (c >= 32 && c < 127) ? static_cast<char>(c) : '?';
        ++outIdx;
    }
    while (outIdx > 0 && isspace(static_cast<unsigned char>(dst[outIdx - 1]))) {
        --outIdx;
    }
    dst[outIdx] = '\0';
}

void setSlot(
    InstrumentSlot &slot,
    const char *symbol,
    const char *label,
    const char *shortLabel,
    const char *currency
) {
    copyTrimmedAscii(slot.symbol, sizeof(slot.symbol), symbol);
    copyTrimmedAscii(slot.label, sizeof(slot.label), label);
    copyTrimmedAscii(slot.shortLabel, sizeof(slot.shortLabel), shortLabel);
    copyTrimmedAscii(slot.currency, sizeof(slot.currency), currency);
    slot.alarm = {false, 0.0f, 0.0f};
}

}  // namespace

void SettingsStore::populateDefaults(AppSettings &out) {
    memset(&out, 0, sizeof(out));
    setSlot(out.slots[0], SYNTH_GRAM_GOLD_SYMBOL, "GR ALTIN", "GR ALT", "TRY");
    setSlot(out.slots[1], "USDTRY=X", "USD/TRY", "USD/TL", "TRY");
    setSlot(out.slots[2], "BTC-USD", "BITCOIN", "BTC", "USD");
    out.refreshIntervalSec = DEFAULT_REFRESH_INTERVAL_SEC;
    out.soundMode = AlertSoundMode::TURKISH_VOICE;
    out.soundVolume = DEFAULT_SOUND_VOLUME;
}

void SettingsStore::sanitize(AppSettings &settings) {
    if (settings.refreshIntervalSec < MIN_REFRESH_INTERVAL_SEC) {
        settings.refreshIntervalSec = MIN_REFRESH_INTERVAL_SEC;
    } else if (settings.refreshIntervalSec > MAX_REFRESH_INTERVAL_SEC) {
        settings.refreshIntervalSec = MAX_REFRESH_INTERVAL_SEC;
    }

    if (settings.soundMode != AlertSoundMode::SILENT) {
        settings.soundMode = AlertSoundMode::TURKISH_VOICE;
    }

    if (settings.soundVolume < MIN_SOUND_VOLUME) {
        settings.soundVolume = MIN_SOUND_VOLUME;
    } else if (settings.soundVolume > MAX_SOUND_VOLUME) {
        settings.soundVolume = MAX_SOUND_VOLUME;
    }

    AppSettings defaults;
    populateDefaults(defaults);

    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        InstrumentSlot &s = settings.slots[i];
        copyTrimmedAscii(s.symbol, sizeof(s.symbol), s.symbol);
        copyTrimmedAscii(s.label, sizeof(s.label), s.label);
        copyTrimmedAscii(s.shortLabel, sizeof(s.shortLabel), s.shortLabel);
        copyTrimmedAscii(s.currency, sizeof(s.currency), s.currency);

        if (s.symbol[0] == '\0') {
            s = defaults.slots[i];
            continue;
        }
        if (s.label[0] == '\0') {
            snprintf(s.label, sizeof(s.label), "%.11s", s.symbol);
        }
        if (s.shortLabel[0] == '\0') {
            snprintf(s.shortLabel, sizeof(s.shortLabel), "%.6s", s.label);
        }
        if (s.currency[0] == '\0') {
            if (strcmp(s.symbol, SYNTH_GRAM_GOLD_SYMBOL) == 0 || strstr(s.symbol, ".IS") != nullptr ||
                strstr(s.symbol, "TRY") != nullptr) {
                strlcpy(s.currency, "TRY", sizeof(s.currency));
            } else {
                strlcpy(s.currency, "USD", sizeof(s.currency));
            }
        }

        if (!isfinite(s.alarm.abovePrice) || s.alarm.abovePrice < 0.0f) {
            s.alarm.abovePrice = 0.0f;
        }
        if (!isfinite(s.alarm.belowPrice) || s.alarm.belowPrice < 0.0f) {
            s.alarm.belowPrice = 0.0f;
        }
        if (s.alarm.abovePrice <= 0.0f && s.alarm.belowPrice <= 0.0f) {
            s.alarm.enabled = false;
        }
    }
}

bool SettingsStore::load(AppSettings &out) {
    populateDefaults(out);

    Preferences prefs;
    if (!prefs.begin(kNvsNamespace, true)) {
        return false;
    }

    if (!prefs.isKey("init")) {
        prefs.end();
        return true;
    }

    String ssid = prefs.getString("wifi_ssid", "");
    String pass = prefs.getString("wifi_pass", "");
    strlcpy(out.wifiSsid, ssid.c_str(), sizeof(out.wifiSsid));
    strlcpy(out.wifiPass, pass.c_str(), sizeof(out.wifiPass));

    out.refreshIntervalSec = prefs.getUShort("refresh_s", DEFAULT_REFRESH_INTERVAL_SEC);
    out.soundMode = static_cast<AlertSoundMode>(
        prefs.getUChar("snd_mode", static_cast<uint8_t>(AlertSoundMode::TURKISH_VOICE)));
    out.soundVolume = prefs.getUChar("snd_vol", DEFAULT_SOUND_VOLUME);

    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        char key[16];
        snprintf(key, sizeof(key), "s%u_sym", static_cast<unsigned>(i));
        if (prefs.isKey(key)) {
            strlcpy(out.slots[i].symbol, prefs.getString(key, out.slots[i].symbol).c_str(),
                    sizeof(out.slots[i].symbol));
        }
        snprintf(key, sizeof(key), "s%u_lbl", static_cast<unsigned>(i));
        if (prefs.isKey(key)) {
            strlcpy(out.slots[i].label, prefs.getString(key, out.slots[i].label).c_str(),
                    sizeof(out.slots[i].label));
        }
        snprintf(key, sizeof(key), "s%u_shrt", static_cast<unsigned>(i));
        if (prefs.isKey(key)) {
            strlcpy(out.slots[i].shortLabel, prefs.getString(key, out.slots[i].shortLabel).c_str(),
                    sizeof(out.slots[i].shortLabel));
        }
        snprintf(key, sizeof(key), "s%u_cur", static_cast<unsigned>(i));
        if (prefs.isKey(key)) {
            strlcpy(out.slots[i].currency, prefs.getString(key, out.slots[i].currency).c_str(),
                    sizeof(out.slots[i].currency));
        }
        snprintf(key, sizeof(key), "s%u_aen", static_cast<unsigned>(i));
        out.slots[i].alarm.enabled = prefs.getBool(key, false);

        snprintf(key, sizeof(key), "s%u_ahi", static_cast<unsigned>(i));
        out.slots[i].alarm.abovePrice = prefs.getFloat(key, 0.0f);

        snprintf(key, sizeof(key), "s%u_alo", static_cast<unsigned>(i));
        out.slots[i].alarm.belowPrice = prefs.getFloat(key, 0.0f);
    }

    prefs.end();
    sanitize(out);
    return true;
}

bool SettingsStore::saveWifi(const char *ssid, const char *pass) {
    Preferences prefs;
    if (!prefs.begin(kNvsNamespace, false)) {
        return false;
    }
    prefs.putBool("init", true);
    prefs.putString("wifi_ssid", ssid ? ssid : "");
    prefs.putString("wifi_pass", pass ? pass : "");
    prefs.end();
    return true;
}

bool SettingsStore::clearWifi() {
    Preferences prefs;
    if (!prefs.begin(kNvsNamespace, false)) {
        return false;
    }
    prefs.remove("wifi_ssid");
    prefs.remove("wifi_pass");
    prefs.end();
    return true;
}

bool SettingsStore::saveDashboardConfig(const AppSettings &in) {
    AppSettings clean = in;
    sanitize(clean);

    Preferences prefs;
    if (!prefs.begin(kNvsNamespace, false)) {
        return false;
    }
    prefs.putBool("init", true);
    prefs.putUShort("refresh_s", clean.refreshIntervalSec);
    prefs.putUChar("snd_mode", static_cast<uint8_t>(clean.soundMode));
    prefs.putUChar("snd_vol", clean.soundVolume);

    for (size_t i = 0; i < SLOT_COUNT; ++i) {
        char key[16];
        snprintf(key, sizeof(key), "s%u_sym", static_cast<unsigned>(i));
        prefs.putString(key, clean.slots[i].symbol);
        snprintf(key, sizeof(key), "s%u_lbl", static_cast<unsigned>(i));
        prefs.putString(key, clean.slots[i].label);
        snprintf(key, sizeof(key), "s%u_shrt", static_cast<unsigned>(i));
        prefs.putString(key, clean.slots[i].shortLabel);
        snprintf(key, sizeof(key), "s%u_cur", static_cast<unsigned>(i));
        prefs.putString(key, clean.slots[i].currency);
        snprintf(key, sizeof(key), "s%u_aen", static_cast<unsigned>(i));
        prefs.putBool(key, clean.slots[i].alarm.enabled);
        snprintf(key, sizeof(key), "s%u_ahi", static_cast<unsigned>(i));
        prefs.putFloat(key, clean.slots[i].alarm.abovePrice);
        snprintf(key, sizeof(key), "s%u_alo", static_cast<unsigned>(i));
        prefs.putFloat(key, clean.slots[i].alarm.belowPrice);
    }

    prefs.end();
    return true;
}
