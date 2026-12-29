/*
 * Pilote double manette NES via PIO1 (carte_pico56)
 * Lit simultanement NES1 (GPIO 27) et NES2 (GPIO 28) via nes.pio (in pins, 2)
 */

#include "nes_ctrl.h"
#include "config.h"
#include "nes.pio.h"

#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"

static PIO     s_nesPio    = pio1;
static int     s_nesSm     = -1;
static uint8_t s_nesState1 = 0xFFu;
static uint8_t s_nesState2 = 0xFFu;

uint8_t nes_get_state_1(void)
{
    return s_nesState1;
}

uint8_t nes_get_state_2(void)
{
    return s_nesState2;
}

uint8_t nes_read_blocking(void)
{
    nes_read_start();
    nes_read_finish();
    return s_nesState1;
}

bool nes_begin(void)
{
    if (!pio_can_add_program(s_nesPio, &nes_program)) {
        return false;
    }
    int sm = pio_claim_unused_sm(s_nesPio, true);
    if (sm < 0) {
        return false;
    }
    s_nesSm = sm;

    uint offset = pio_add_program(s_nesPio, &nes_program);
    pio_sm_config c = nes_program_get_default_config(offset);

    sm_config_set_sideset_pins(&c, PIN_NES_CLOCK);
    sm_config_set_in_pins(&c, PIN_NES_DATA1);
    sm_config_set_set_pins(&c, PIN_NES_LATCH, 1);

    pio_gpio_init(s_nesPio, PIN_NES_CLOCK);
    pio_gpio_init(s_nesPio, PIN_NES_DATA1);
    pio_gpio_init(s_nesPio, PIN_NES_DATA2);
    pio_gpio_init(s_nesPio, PIN_NES_LATCH);

    gpio_pull_up(PIN_NES_DATA1);
    gpio_pull_up(PIN_NES_DATA2);

    pio_sm_set_pindirs_with_mask(
        s_nesPio, (uint)s_nesSm,
        (1u << PIN_NES_CLOCK) | (1u << PIN_NES_LATCH),
        (1u << PIN_NES_CLOCK) | (1u << PIN_NES_DATA1) | (1u << PIN_NES_DATA2) | (1u << PIN_NES_LATCH));

    // Dual NES: 2 bits per clock * 8 clocks = 16 bits autopush
    sm_config_set_in_shift(&c, false, true, 16);
    sm_config_set_clkdiv(&c, 266.0f);

    pio_set_irq0_source_enabled(s_nesPio,
                                (enum pio_interrupt_source)(pis_interrupt0 + s_nesSm),
                                false);
    pio_sm_clear_fifos(s_nesPio, (uint)s_nesSm);
    pio_sm_init(s_nesPio, (uint)s_nesSm, offset, &c);
    pio_sm_set_enabled(s_nesPio, (uint)s_nesSm, true);
    sleep_us(5);

    return true;
}

void __not_in_flash_func(nes_read_start)(void)
{
    if (s_nesSm >= 0) {
        pio_interrupt_clear(s_nesPio, 0);
    }
}

void __not_in_flash_func(nes_read_finish)(void)
{
    if (s_nesSm < 0 || pio_sm_is_rx_fifo_empty(s_nesPio, (uint)s_nesSm)) {
        return;
    }
    uint32_t value = pio_sm_get(s_nesPio, (uint)s_nesSm);

    uint8_t value1 = 0x00u;
    uint8_t value2 = 0x00u;
    uint8_t mask = 0x01u;

    for (int i = 0; i < 8; ++i) {
        if (value & mask) value1 |= mask;
        value >>= 1;
        if (value & mask) value2 |= mask;
        mask <<= 1;
    }
    s_nesState1 = value1;
    s_nesState2 = value2;
}
