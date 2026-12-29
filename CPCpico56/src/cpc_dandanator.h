#ifndef CPC_DANDANATOR_H
#define CPC_DANDANATOR_H

#include <stdint.h>

static inline int dandanator_insert(const char *path) { (void)path; return -1; }
static inline void dandanator_eject(void) {}
static inline int dandanator_is_inserted(void) { return 0; }
static inline int dandanator_trap_write(uint16_t pc, uint8_t opcode, uint8_t val) {
    (void)pc; (void)opcode; (void)val; return 0;
}
static inline void dandanator_trap_ret(void) {}
static inline uint8_t *dandanator_get_mapped_bank(void) { return nullptr; }
static inline void dandanator_reset(void) {}

#endif /* CPC_DANDANATOR_H */
