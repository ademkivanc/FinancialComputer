#include "audio_alert.h"

#include <Arduino.h>
#include <ctype.h>
#include <driver/gpio.h>
#include <math.h>
#include <string.h>

#include "config.h"
#include "voice_clips_tr.h"

namespace {

constexpr float kTwoPi = 6.28318530718f;

float volumeToGain(uint8_t volumePct) {
    uint8_t clamped = volumePct;
    if (clamped < MIN_SOUND_VOLUME) {
        clamped = MIN_SOUND_VOLUME;
    } else if (clamped > MAX_SOUND_VOLUME) {
        clamped = MAX_SOUND_VOLUME;
    }
    const float t = static_cast<float>(clamped - MIN_SOUND_VOLUME) /
                    static_cast<float>(MAX_SOUND_VOLUME - MIN_SOUND_VOLUME);
    // Boosted gain curve with soft-limiting for 3.7V battery operation (0.35x .. 1.85x)
    return 0.35f + t * 1.50f;
}

int16_t clampInt16(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return static_cast<int16_t>(v);
}

}  // namespace

AudioAlert::AudioAlert()
    : txChan_(nullptr),
      queue_(nullptr),
      taskHandle_(nullptr),
      available_(false),
      playing_(false),
      cancelFlag_(false) {
    memset(stereoBuf_, 0, sizeof(stereoBuf_));
}

bool AudioAlert::begin() {
    i2s_chan_config_t chanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chanCfg.dma_desc_num = 8;
    chanCfg.dma_frame_num = 256;
    chanCfg.auto_clear = true;
    esp_err_t err = i2s_new_channel(&chanCfg, &txChan_, nullptr);
    if (err != ESP_OK || txChan_ == nullptr) {
        Serial.printf("[AUDIO] I2S kanal olusturulamadi: %d\n", static_cast<int>(err));
        return false;
    }

    i2s_std_config_t stdCfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = static_cast<gpio_num_t>(PIN_I2S_BCLK),
            .ws = static_cast<gpio_num_t>(PIN_I2S_LRC),
            .dout = static_cast<gpio_num_t>(PIN_I2S_DOUT),
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    stdCfg.clk_cfg.bclk_div = 0;

    err = i2s_channel_init_std_mode(txChan_, &stdCfg);
    if (err != ESP_OK) {
        Serial.printf("[AUDIO] I2S std init hatasi: %d\n", static_cast<int>(err));
        i2s_del_channel(txChan_);
        txChan_ = nullptr;
        return false;
    }

    err = i2s_channel_enable(txChan_);
    if (err != ESP_OK) {
        Serial.printf("[AUDIO] I2S enable hatasi: %d\n", static_cast<int>(err));
        i2s_del_channel(txChan_);
        txChan_ = nullptr;
        return false;
    }

    // Preload silence so MAX98357A locks clock cleanly with zero startup pop.
    writeSilenceMs(100);

    queue_ = xQueueCreate(4, sizeof(AudioJob));
    if (queue_ == nullptr) {
        i2s_channel_disable(txChan_);
        i2s_del_channel(txChan_);
        txChan_ = nullptr;
        return false;
    }

    const BaseType_t ok = xTaskCreate(
        taskEntry, "AudioTask", 4096, this, 3, &taskHandle_);
    if (ok != pdPASS) {
        vQueueDelete(queue_);
        queue_ = nullptr;
        i2s_channel_disable(txChan_);
        i2s_del_channel(txChan_);
        txChan_ = nullptr;
        return false;
    }

    available_ = true;
    Serial.printf("[AUDIO] MAX98357A I2S hazir (BCLK=%d, LRC=%d, DOUT=%d, %u Hz)\n",
                  PIN_I2S_BCLK, PIN_I2S_LRC, PIN_I2S_DOUT, static_cast<unsigned>(AUDIO_SAMPLE_RATE));
    return true;
}

void AudioAlert::playAlarm(
    const char *symbol,
    const char *label,
    AlarmDirection dir,
    AlertSoundMode mode,
    uint8_t volumePct
) {
    if (!available_ || queue_ == nullptr || mode == AlertSoundMode::SILENT) {
        return;
    }

    AudioJob job{};
    strlcpy(job.symbol, symbol ? symbol : "", sizeof(job.symbol));
    strlcpy(job.label, label ? label : "", sizeof(job.label));
    job.dir = (dir == AlarmDirection::BELOW) ? AlarmDirection::BELOW : AlarmDirection::ABOVE;
    job.mode = mode;
    job.volumePct = volumePct;

    cancelFlag_ = false;
    xQueueSend(queue_, &job, 0);
}

void AudioAlert::playTest(AlertSoundMode mode, AlarmDirection dir, uint8_t volumePct) {
    if (mode == AlertSoundMode::SILENT) {
        return;
    }
    stop();
    for (int i = 0; i < 10 && playing_; ++i) {
        vTaskDelay(pdMS_TO_TICKS(15));
    }
    playAlarm("USDTRY=X", "USD/TRY", dir, mode, volumePct);
}

void AudioAlert::stop() {
    cancelFlag_ = true;
    if (queue_ != nullptr) {
        xQueueReset(queue_);
    }
}

void AudioAlert::taskEntry(void *param) {
    AudioAlert *self = static_cast<AudioAlert *>(param);
    if (self != nullptr) {
        self->taskLoop();
    }
    vTaskDelete(nullptr);
}

void AudioAlert::taskLoop() {
    AudioJob job{};
    for (;;) {
        if (xQueueReceive(queue_, &job, portMAX_DELAY) == pdTRUE) {
            if (!cancelFlag_) {
                processJob(job);
            }
        }
    }
}

void AudioAlert::writeStereoFrames(size_t frameCount) {
    if (txChan_ == nullptr || frameCount == 0) {
        return;
    }
    size_t written = 0;
    const esp_err_t err = i2s_channel_write(
        txChan_, stereoBuf_, frameCount * sizeof(int16_t) * 2, &written, pdMS_TO_TICKS(500));
    if (err != ESP_OK) {
        Serial.printf("[AUDIO] i2s_channel_write hata: %d\n", static_cast<int>(err));
    }
}

void AudioAlert::writeSilenceMs(uint32_t ms) {
    memset(stereoBuf_, 0, sizeof(stereoBuf_));
    size_t remaining = (static_cast<size_t>(AUDIO_SAMPLE_RATE) * ms) / 1000;
    while (remaining > 0) {
        const size_t n = (remaining > kChunkFrames) ? kChunkFrames : remaining;
        writeStereoFrames(n);
        remaining -= n;
    }
}

void AudioAlert::playSoftTone(float freqHz, uint32_t durationMs, float gain) {
    const size_t totalFrames = (static_cast<size_t>(AUDIO_SAMPLE_RATE) * durationMs) / 1000;
    if (totalFrames == 0) {
        return;
    }

    size_t attackFrames = (static_cast<size_t>(AUDIO_SAMPLE_RATE) * 20) / 1000;
    size_t decayFrames = (static_cast<size_t>(AUDIO_SAMPLE_RATE) * 50) / 1000;
    if (attackFrames + decayFrames > totalFrames) {
        attackFrames = totalFrames / 3;
        decayFrames = totalFrames / 2;
    }

    size_t idx = 0;
    while (idx < totalFrames && !cancelFlag_) {
        const size_t chunk = ((totalFrames - idx) > kChunkFrames) ? kChunkFrames : (totalFrames - idx);
        for (size_t i = 0; i < chunk; ++i) {
            const size_t sIdx = idx + i;
            float env = 1.0f;
            if (sIdx < attackFrames && attackFrames > 0) {
                const float t = static_cast<float>(sIdx) / static_cast<float>(attackFrames);
                env = 0.5f * (1.0f - cosf(3.14159265f * t));
            } else if (sIdx >= (totalFrames - decayFrames) && decayFrames > 0) {
                const float t = static_cast<float>(totalFrames - sIdx) / static_cast<float>(decayFrames);
                env = 0.5f * (1.0f - cosf(3.14159265f * t));
            }

            const float phase = kTwoPi * freqHz * (static_cast<float>(sIdx) / static_cast<float>(AUDIO_SAMPLE_RATE));
            const float wave = sinf(phase);
            const float toneGain = (gain > 1.15f) ? 1.15f : gain;
            const int16_t sample = clampInt16(static_cast<int32_t>(wave * env * toneGain * 26000.0f));
            stereoBuf_[i * 2] = sample;
            stereoBuf_[i * 2 + 1] = sample;
        }
        writeStereoFrames(chunk);
        idx += chunk;
    }
}

void AudioAlert::playPcmClip(uint8_t clipId, float gain) {
    const VoiceClipData &clip = getVoiceClip(static_cast<VoiceClipId>(clipId));
    if (clip.samples == nullptr || clip.sampleCount == 0) {
        return;
    }

    size_t idx = 0;
    while (idx < clip.sampleCount && !cancelFlag_) {
        const size_t chunk =
            ((clip.sampleCount - idx) > kChunkFrames) ? kChunkFrames : (clip.sampleCount - idx);
        for (size_t i = 0; i < chunk; ++i) {
            const int16_t raw = static_cast<int16_t>(pgm_read_word(&clip.samples[idx + i]));
            const float norm = (static_cast<float>(raw) / 32768.0f) * gain;
            const float limited = (gain > 1.0f) ? tanhf(norm) : norm;
            const int16_t scaled = clampInt16(static_cast<int32_t>(limited * 32000.0f));
            stereoBuf_[i * 2] = scaled;
            stereoBuf_[i * 2 + 1] = scaled;
        }
        writeStereoFrames(chunk);
        idx += chunk;
    }
}

void AudioAlert::processJob(const AudioJob &job) {
    if (txChan_ == nullptr || job.mode == AlertSoundMode::SILENT) {
        return;
    }

    playing_ = true;
    const float gain = volumeToGain(job.volumePct);
    Serial.printf("[AUDIO] Caliniyor: mode=%u dir=%u vol=%u%% gain=%.3f sym=%s\n",
                  static_cast<unsigned>(job.mode),
                  static_cast<unsigned>(job.dir),
                  static_cast<unsigned>(job.volumePct),
                  gain,
                  job.symbol);

    writeSilenceMs(30);

    // Brief soft attention ping followed by 3x Turkish spoken alert
    playSoftTone(784.0f, 90, gain * 0.85f);
    if (!cancelFlag_) writeSilenceMs(60);
    const VoiceClipId dirClip = (job.dir == AlarmDirection::BELOW)
                                    ? VoiceClipId::CLIP_LIMIT_ALTINA_DUSTU
                                    : VoiceClipId::CLIP_LIMIT_USTUNE_CIKTI;
    for (uint8_t rep = 0; rep < 3 && !cancelFlag_; ++rep) {
        playPcmClip(static_cast<uint8_t>(dirClip), gain);
        if (rep + 1 < 3 && !cancelFlag_) {
            writeSilenceMs(450);
        }
    }

    // Drain DMA ring with zeros; channel stays enabled with auto_clear=true (no clicks).
    writeSilenceMs(160);
    playing_ = false;
}
