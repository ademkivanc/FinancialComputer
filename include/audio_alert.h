#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <driver/i2s_std.h>
#include <stdint.h>

#include "app_types.h"

/**
 * Zero-library I2S audio alert engine driving MAX98357A via ESP-IDF driver/i2s_std.
 * Supports synthesized soft chimes and Flash-resident 4-bit IMA-ADPCM Turkish clips.
 */
class AudioAlert {
public:
    AudioAlert();

    /**
     * Configures ESP32-C3 I2S TX peripheral and starts the playback worker task.
     */
    bool begin();

    /**
     * Queues an alert audio sequence for a triggered instrument alarm.
     */
    void playAlarm(
        const char *symbol,
        const char *label,
        AlarmDirection dir,
        AlertSoundMode mode,
        uint8_t volumePct
    );

    /**
     * Queues a test audio sequence using USD/TRY as a sample instrument.
     */
    void playTest(AlertSoundMode mode, AlarmDirection dir, uint8_t volumePct);

    /**
     * Stops any ongoing playback promptly and clears queued jobs.
     */
    void stop();

    /**
     * Returns true while audio is actively streaming to MAX98357A.
     */
    bool isPlaying() const { return playing_; }

    /**
     * Returns true if the I2S TX driver initialized successfully.
     */
    bool isAvailable() const { return available_; }

private:
    struct AudioJob {
        char symbol[24];
        char label[12];
        AlarmDirection dir;
        AlertSoundMode mode;
        uint8_t volumePct;
    };

    static constexpr size_t kChunkFrames = 256;

    i2s_chan_handle_t txChan_;
    QueueHandle_t queue_;
    TaskHandle_t taskHandle_;
    bool available_;
    volatile bool playing_;
    volatile bool cancelFlag_;
    int16_t stereoBuf_[kChunkFrames * 2];

    static void taskEntry(void *param);
    void taskLoop();
    void processJob(const AudioJob &job);

    void writeSilenceMs(uint32_t ms);
    void writeStereoFrames(size_t frameCount);
    void playSoftTone(float freqHz, uint32_t durationMs, float gain);
    void playPcmClip(uint8_t clipId, float gain);
};
