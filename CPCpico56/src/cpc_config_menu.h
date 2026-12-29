#ifndef CPC_CONFIG_MENU_H
#define CPC_CONFIG_MENU_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void cpc_config_menu_open(void);
void cpc_config_menu_close(void);
bool cpc_config_menu_is_open(void);
void cpc_config_menu_render(void);
void cpc_config_menu_key(uint8_t key);

#ifdef __cplusplus
}
#endif

#endif /* CPC_CONFIG_MENU_H */
