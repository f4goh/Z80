/*
 * Pilote double manette NES via PIO1 (carte_pico56)
 */

#ifndef NES_CTRL_H
#define NES_CTRL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool    nes_begin(void);
void    nes_read_start(void);
void    nes_read_finish(void);
uint8_t nes_get_state_1(void);
uint8_t nes_get_state_2(void);
uint8_t nes_read_blocking(void);

#ifdef __cplusplus
}
#endif

#endif /* NES_CTRL_H */
