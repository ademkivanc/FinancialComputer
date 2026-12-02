#pragma once

#include <stdint.h>

#include "app_types.h"

/**
 * Abstract display interface decoupling OLED (128x64) and future 2.8" SPI TFT (320x240)
 * renderers from finance, alarm, web, and application logic.
 */
class IDisplayRenderer {
public:
    virtual ~IDisplayRenderer() = default;

    /**
     * Probes and initializes the underlying display hardware.
     */
    virtual bool begin() = 0;

    /**
     * Returns true if the display hardware initialized successfully.
     */
    virtual bool isAvailable() const = 0;

    /**
     * Returns hardware address (e.g., I2C 0x3C) or 0 if not applicable/unavailable.
     */
    virtual uint8_t address() const = 0;

    /**
     * Shows a startup splash screen.
     */
    virtual void showSplash(const char *title, const char *subtitle) = 0;

    /**
     * Shows AP Wi-Fi setup instructions on screen.
     */
    virtual void showApSetup(const char *apSsid, const char *ipStr) = 0;

    /**
     * Shows a full-screen status or error message.
     */
    virtual void showMessage(const char *title, const char *detail, bool isError = false) = 0;

    /**
     * Renders the 4-instrument dashboard screen.
     */
    virtual void renderDashboard(const DashboardViewModel &vm) = 0;

    /**
     * Renders the single-instrument detail + chart screen.
     */
    virtual void renderDetail(const DetailViewModel &vm) = 0;

    /**
     * Renders the active price alarm takeover screen.
     */
    virtual void renderAlarm(const ActiveAlarmInfo &alarm, bool blinkOn) = 0;
};
