#ifndef CPC_MONITOR_H
#define CPC_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void cpc_monitor_init(void);
void cpc_monitor_open(void);
void cpc_monitor_close(void);
bool cpc_monitor_is_open(void);
void cpc_monitor_render(void);
void cpc_monitor_key(uint8_t ascii);

extern volatile bool g_cpc_bp_active;
bool cpc_bp_check_pc(uint16_t pc);
void cpc_monitor_break_hit(uint16_t pc);

#ifdef __cplusplus
}
#endif

#endif /* CPC_MONITOR_H */
