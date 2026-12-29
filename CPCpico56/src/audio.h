#ifndef C64_AUDIO_H
#define C64_AUDIO_H

#include <stdbool.h>
#include <stdint.h>
#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    AUDIO_OUT_HDMI = 0,
    AUDIO_OUT_I2S  = 1,
    AUDIO_OUT_PWM  = 2
} AudioOutputMode;

void    audioInit(int sampleRate);
void    audioReset(void);

void    audioSetOutputMode(uint8_t mode);
uint8_t audioGetOutputMode(void);

void    audioSetMute(bool mute);
bool    audioGetMute(void);
void    audioSetVolume(uint8_t percent);
uint8_t audioGetVolume(void);
void    audioSetDcFilter(bool enable);
bool    audioGetDcFilter(void);

// Called by SID (MOS6581) to push a 16-bit sample into the ring buffer
void    audioPushSidSample(int16_t left, int16_t right);

// Called by VGA Core 1 on each scanline (31.5 kHz) to update Dual PWM Mono
void    audioUpdateScanline(void);

#ifdef __cplusplus
}
#endif

#endif /* C64_AUDIO_H */
