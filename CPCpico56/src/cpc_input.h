#ifndef CPC_INPUT_H
#define CPC_INPUT_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void cpc_input_init(void);
void cpc_input_reset_keys(void);
void cpc_input_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* CPC_INPUT_H */
