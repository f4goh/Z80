/*
 * Amstrad CPC 464/6128 Emulator (Caprice32) for carte_pico56 (RP2040 VGA 12-bit, No PSRAM)
 */

#ifndef CPC_PICO56_CONFIG_H
#define CPC_PICO56_CONFIG_H

/* VGA (PIO0 SM0/SM1) : 2 sync + 12 bits RGB (GPIO 0..13) */
#define PIN_VGA_SYNC_BASE       0U   /* GPIO 0: HSYNC, GPIO 1: VSYNC */
#define PIN_VGA_RGB_BASE        2U   /* GPIO 2..13 : B(4), G(4), R(4) */

/* Clavier PS/2 (PIO1 SM0, CLOCK == DATA + 1) */
#define PIN_PS2_DATA            14U
#define PIN_PS2_CLOCK           15U

/* Carte MicroSD (SPI0) */
#define SD_SPI_PORT             spi0
#define PIN_SD_MISO             16U
#define PIN_SD_CS               17U
#define PIN_SD_SCK              18U
#define PIN_SD_MOSI             19U

/* Audio Dual PWM Mono (GPIO 20 & GPIO 21, meme slice PWM) */
#define PIN_AUDIO_PWM           20U
#define AUDIO_FILTER_ALPHA      220

/* Manette NES unique (PIO1 SM1) */
#define PIN_NES_CLOCK           22U
#define PIN_NES_LATCH           26U
#define PIN_NES_DATA1           27U
#define PIN_NES_DATA2           28U

/* LED d'activite embarquee Pico */
#define CPC_PIN_LED             25U

/* Audio : ~31469 Hz synchronise sur les scanlines VGA (25.175 MHz / 800) */
#define SAMPLE_FREQUENCY        31469U
#define AUDIO_SAMPLE_RATE       31469U

/* CPC Display Geometry (320x240 -> 640x480 VGA 2x) */
#define CPC_FB_WIDTH            320
#define CPC_FB_HEIGHT           240

#endif /* CPC_PICO56_CONFIG_H */
