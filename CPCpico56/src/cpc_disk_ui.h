#ifndef CPC_DISK_UI_H
#define CPC_DISK_UI_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void cpc_disk_ui_init(void);
void cpc_disk_ui_show(void);
void cpc_disk_ui_hide(void);
bool cpc_disk_ui_is_visible(void);
void cpc_disk_ui_render(void);
void cpc_disk_ui_key(uint8_t scancode, bool extended);

#ifdef __cplusplus
}
#endif

#endif /* CPC_DISK_UI_H */
