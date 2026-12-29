#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include "config.h"

#define FB_WIDTH                CPC_FB_WIDTH
#define FB_HEIGHT               CPC_FB_HEIGHT

#define SDCARD_SPI_BUS          SD_SPI_PORT
#define SDCARD_PIN_SPI0_CS      PIN_SD_CS
#define SDCARD_PIN_SPI0_SCK     PIN_SD_SCK
#define SDCARD_PIN_SPI0_MOSI    PIN_SD_MOSI
#define SDCARD_PIN_SPI0_MISO    PIN_SD_MISO

#define PS2_PIN_DATA            PIN_PS2_DATA
#define PS2_PIN_CLK             PIN_PS2_CLOCK

#endif /* BOARD_CONFIG_H */
