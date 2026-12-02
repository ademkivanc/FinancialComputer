#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <functional>

#include "app_types.h"

/**
 * Callbacks injected by the application coordinator to keep WebPortal decoupled from globals.
 */
struct WebPortalHooks {
    std::function<void(String &outJson)> getStateJson;
    std::function<bool(const AppSettings &newCfg, String &outError)> saveConfig;
    std::function<bool(const char *action, int slot, int range)> controlAction;
    std::function<bool(const char *query, String &outJson)> searchSymbols;
    std::function<void()> dismissAlarm;
    std::function<void(uint8_t mode, uint8_t dir, uint8_t vol)> testSound;
    std::function<bool(const char *ssid, const char *pass)> saveWifi;
    std::function<void()> resetWifi;
};

/**
 * Serves either the AP Captive Portal (first-boot Wi-Fi setup) or the STA Local Web Dashboard.
 */
class WebPortal {
public:
    WebPortal();

    /**
     * Starts SoftAP + DNS Captive Portal for Wi-Fi provisioning.
     */
    bool beginAp(const char *apSsid, const WebPortalHooks &hooks);

    /**
     * Starts mDNS and the local management HTTP server in STA mode.
     */
    bool beginSta(const char *mdnsHost, const WebPortalHooks &hooks);

    /**
     * Processes pending HTTP/DNS requests and deferred reboot scheduling.
     */
    void handleClient();

    /**
     * Refreshes or restarts mDNS advertisement so .local stays reachable.
     */
    void refreshMdns(bool restart = false);

    /**
     * Returns true when running in AP Captive Portal mode.
     */
    bool isApMode() const { return apMode_; }

private:
    WebServer server_;
    DNSServer dns_;
    WebPortalHooks hooks_;
    char mdnsHost_[32];
    bool apMode_;
    bool started_;
    bool rebootPending_;
    uint32_t rebootAtMs_;

    void registerCommonWifiRoutes();
    void registerStaRoutes();
    void scheduleReboot(uint32_t delayMs);

    void handleWifiScan();
    void handleWifiSave();
    void handleWifiReset();
    void handleGetState();
    void handleSaveConfig();
    void handleControl();
    void handleSearch();
    void handleDismissAlarm();
    void handleTestAudio();
    void sendJson(int code, const String &json);
};
