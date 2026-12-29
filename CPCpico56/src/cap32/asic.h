#ifndef ASIC_H
#define ASIC_H

#include "cap32.h"

struct asic_t {
   bool locked;
   bool extend_border;
   unsigned int hscroll;
   unsigned int vscroll;
   bool raster_interrupt;
   byte interrupt_vector;
   byte irq_cause;
};

extern asic_t asic;
extern byte *pbRegisterPage;

static inline void asic_reset() {}
static inline void asic_poke_lock_sequence(byte val) { (void)val; }
static inline void asic_dma_cycle() {}
static inline bool asic_register_page_write(word addr, byte val) { (void)addr; (void)val; return false; }
static inline void asic_draw_sprites() {}
static inline void asic_flush_palette() {}
static inline void asic_snapshot_palette() {}
static inline void asic_ga_palette_write(int pen, byte ink_value) { (void)pen; (void)ink_value; }

#endif
