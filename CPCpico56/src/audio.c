/*
 * Pilote Audio Dual PWM Mono pour C64 sur carte_pico56 (RP2040)
 * Sortie sur GPIO 20 & GPIO 21 (meme slice PWM), mise a jour a 31.5 kHz
 * depuis le callback fin de scanline VGA (Core 1).
 */

#include "audio.h"
#include "config.h"

#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"

#define PWM_WRAP 1024U

static uint     s_audioSlice = 0;
static bool     s_hwInited   = false;
static bool     s_mute       = false;
static uint8_t  s_volPercent = 100u;
static uint16_t s_volScale   = 256u;
static bool     s_dcFilter   = false; /* Raw crisp PWM by default (avoid low-pass muffling at 15.7 kHz) */
static int32_t  s_lp         = 512;

#define PCM_RING_SIZE 1024U
#define PCM_RING_MASK (PCM_RING_SIZE - 1U)

static volatile int16_t  s_pcmRing[PCM_RING_SIZE];
static volatile uint16_t s_pcmHead = 0;
static volatile uint16_t s_pcmTail = 0;

void audioInit(int sampleRate)
{
    (void)sampleRate;
    if (s_hwInited) return;

    gpio_set_function(PIN_AUDIO_PWM, GPIO_FUNC_PWM);
    gpio_set_function(PIN_AUDIO_PWM + 1u, GPIO_FUNC_PWM);
    s_audioSlice = pwm_gpio_to_slice_num(PIN_AUDIO_PWM);

    pwm_set_clkdiv_int_frac(s_audioSlice, 1, 0);
    pwm_set_wrap(s_audioSlice, PWM_WRAP);
    pwm_set_both_levels(s_audioSlice, 512u, 512u);
    pwm_set_enabled(s_audioSlice, true);

    s_pcmHead = 0;
    s_pcmTail = 0;
    s_lp = 512;
    s_hwInited = true;
}

void audioReset(void)
{
    s_pcmHead = 0;
    s_pcmTail = 0;
    s_lp = 512;
    if (s_hwInited) {
        pwm_set_both_levels(s_audioSlice, 512u, 512u);
    }
}

void audioSetOutputMode(uint8_t mode)
{
    (void)mode; // Always Dual PWM Mono on carte_pico56
}

uint8_t audioGetOutputMode(void)
{
    return (uint8_t)AUDIO_OUT_PWM;
}

void audioSetMute(bool mute)
{
    s_mute = mute;
}

bool audioGetMute(void)
{
    return s_mute;
}

void audioSetVolume(uint8_t percent)
{
    if (percent > 100u) percent = 100u;
    s_volPercent = percent;
    if (percent >= 100u) {
        s_volScale = 256u;
    } else if (percent == 0u) {
        s_volScale = 0u;
    } else {
        s_volScale = (uint16_t)(((uint32_t)percent * 256u) / 100u);
    }
}

uint8_t audioGetVolume(void)
{
    return s_volPercent;
}

void audioSetDcFilter(bool enable)
{
    s_dcFilter = enable;
}

bool audioGetDcFilter(void)
{
    return s_dcFilter;
}

void __not_in_flash_func(sid_add_sample)(int16_t left, int16_t right)
{
    audioPushSidSample(left, right);
}

void __not_in_flash_func(audioPushSidSample)(int16_t left, int16_t right)
{
    int32_t mono = ((int32_t)left + (int32_t)right) >> 1;
    uint16_t head = s_pcmHead;
    uint16_t next = (uint16_t)((head + 1u) & PCM_RING_MASK);
    if (next != s_pcmTail) {
        s_pcmRing[head] = (int16_t)mono;
        __dmb();
        s_pcmHead = next;
    }
}

void __not_in_flash_func(audioUpdateScanline)(void)
{
    if (!s_hwInited) return;

    /* 15734 Hz: pop 1 sample every 2nd VGA scanline (matches freq_table[5]=15734) */
    static bool s_oddLine = false;
    s_oddLine = !s_oddLine;
    if (s_oddLine) return;

    static int16_t s_lastSample = 0;
    uint16_t tail = s_pcmTail;
    if (tail != s_pcmHead) {
        s_lastSample = s_pcmRing[tail];
        __dmb();
        s_pcmTail = (uint16_t)((tail + 1u) & PCM_RING_MASK);
    }
    int16_t sample = s_lastSample;

    if (s_mute || s_volScale == 0u) {
        pwm_set_both_levels(s_audioSlice, 512u, 512u);
        return;
    }

    int32_t scaled = ((int32_t)sample * (int32_t)s_volScale) >> 8;
    int32_t pwm = (scaled >> 6) + 512;
    if (pwm < 0) pwm = 0;
    if (pwm > 1023) pwm = 1023;

    if (s_dcFilter) {
        s_lp += (AUDIO_FILTER_ALPHA * (pwm - s_lp)) >> 8;
    } else {
        s_lp = pwm;
    }

    int32_t out = s_lp;
    if (out < 0) out = 0;
    if (out > 1023) out = 1023;

    pwm_set_both_levels(s_audioSlice, (uint16_t)out, (uint16_t)out);
}
