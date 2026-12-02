#pragma once

#include "app_types.h"

/**
 * Persists and loads Wi-Fi credentials, dashboard slots, alarm thresholds,
 * and audio preferences in NVS.
 */
class SettingsStore {
public:
    /**
     * Fills settings with factory defaults (Gram Altin, USD/TRY, Bitcoin, BIST 100).
     */
    static void populateDefaults(AppSettings &out);

    /**
     * Normalizes strings, fallback labels, alarm thresholds, and numeric bounds in place.
     */
    static void sanitize(AppSettings &settings);

    /**
     * Loads persisted settings from NVS, falling back to defaults for missing keys.
     */
    bool load(AppSettings &out);

    /**
     * Saves only Wi-Fi SSID and password to NVS.
     */
    bool saveWifi(const char *ssid, const char *pass);

    /**
     * Clears stored Wi-Fi credentials so next boot enters AP setup portal.
     */
    bool clearWifi();

    /**
     * Sanitizes and persists the 4 dashboard slots, alarms, refresh interval, and audio settings.
     */
    bool saveDashboardConfig(const AppSettings &in);
};
