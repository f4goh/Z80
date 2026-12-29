#ifndef CPC_ADAPTER_H
#define CPC_ADAPTER_H

#include <stdint.h>
#include <stdbool.h>

#define CPC_FB_WIDTH  320
#define CPC_FB_HEIGHT 240

#ifdef __cplusplus
extern "C" {
#endif

int  cpc_engine_init(void);
void cpc_engine_reset(void);
void cpc_engine_run_frame(void);

void cpc_key_matrix_set(int row, int bit, int pressed);
uint8_t *cpc_get_keyboard_matrix(void);

/* Disk (.DSK) operations */
int  cpc_disk_insert(int drive, const char *path);
void cpc_disk_eject(int drive);
int  cpc_disk_is_inserted(int drive);
const char *cpc_disk_filename(int drive);

/* Tape (.CDT) operations */
int  cpc_tape_insert(const char *path);
void cpc_tape_eject(void);
int  cpc_tape_is_loaded(void);
void cpc_tape_set_motor(int on);
void cpc_tape_rewind(void);

/* Model & Monitor settings */
void cpc_set_model_type(int model); /* 0=CPC464, 2=CPC6128 */
int  cpc_get_model_type(void);
void cpc_set_monitor_mode(int mode); /* 0=Colour, 1=Green, 2=Grey */
int  cpc_get_monitor_mode(void);

/* Auto-type string into CPC keyboard buffer (or matrix queue) */
void cpc_type_string(const char *str);

/* Flash-embedded DSK & Render Frame Divisor (1=50fps, 2=25fps, 3=17fps, 4=12fps) */
int  cpc_disk_insert_mem(const uint8_t *data, uint32_t size, const char *name);
void cpc_set_fast_render(bool en);
bool cpc_get_fast_render(void);
void cpc_set_render_div(int div);
int  cpc_get_render_div(void);

/* Monitor & Debugger Bridge */
uint8_t cpc_mon_peek(int bank, uint16_t addr);
void    cpc_mon_poke(int bank, uint16_t addr, uint8_t val);
void    cpc_mon_step_one(void);

#ifdef __cplusplus
}
#endif

#endif /* CPC_ADAPTER_H */
