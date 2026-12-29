/*
 * main.c - Point d'entree principal Amstrad CPC (Caprice32) sur carte_pico56 (RP2040 VGA)
 */

#include "board_config.h"
#include "vga.h"
#include "vga-modes.h"
#include "audio.h"
#include "cpc_adapter.h"
#include "cpc_input.h"
#include "cpc_monitor.h"
#include "cpc_config_menu.h"
#include "cpc_disk_ui.h"

#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "hardware/gpio.h"

#include "fatfs/ff.h"

extern void cpc_vga_scanline_cb(uint16_t y, VgaParams *params, uint16_t *pixels);

#define MAX_SYS_CLOCK_KHZ 270000L

static volatile uint32_t g_vgaFrameCount = 0;

static void setClosestClockFreqKhz(uint32_t clockKHz)
{
    if (clockKHz > (uint32_t)MAX_SYS_CLOCK_KHZ) {
        clockKHz = (uint32_t)MAX_SYS_CLOCK_KHZ;
    }
    clockKHz = (clockKHz / 10u) * 10u;

    uint32_t offset = 0;
    while (!set_sys_clock_khz(clockKHz + offset, false)) {
        offset += 10u;
        if (clockKHz > offset && set_sys_clock_khz(clockKHz - offset, false)) {
            break;
        }
    }
}

static void __time_critical_func(on_end_scanline)(void)
{
    audioUpdateScanline();
}

static void __time_critical_func(on_vga_end_frame)(uint64_t frame)
{
    (void)frame;
    g_vgaFrameCount++;
}

volatile uint32_t g_cpc_actual_fps = 50;

static void boot_blink(void)
{
    gpio_init(CPC_PIN_LED);
    gpio_set_dir(CPC_PIN_LED, GPIO_OUT);
    for (int i = 0; i < 3; i++) {
        gpio_put(CPC_PIN_LED, 1);
        sleep_ms(60);
        gpio_put(CPC_PIN_LED, 0);
        sleep_ms(60);
    }
}

int main(void)
{
    vreg_set_voltage(VREG_VOLTAGE_1_20);
    sleep_ms(10);
    boot_blink();

    cpc_engine_init();
    cpc_monitor_init();
    audioInit(SAMPLE_FREQUENCY);

    VgaInitParams initParams;
    initParams.params          = vgaGetParams(VGA_640_480_60HZ, 2);
    initParams.scanlineFn      = cpc_vga_scanline_cb;
    initParams.endOfFrameFn    = on_vga_end_frame;
    initParams.endOfScanlineFn = on_end_scanline;

    uint32_t minClock = vgaMinimumPioClockKHz(&initParams.params);
    uint32_t sysClock = minClock;
    while (sysClock + minClock < (uint32_t)MAX_SYS_CLOCK_KHZ) {
        sysClock += minClock;
    }
    setClosestClockFreqKhz(sysClock);
    vgaInit(initParams);

    cpc_input_init();

    static FATFS fatfs;
    f_mount(&fatfs, "", 0);

    uint32_t last_vga = g_vgaFrameCount;
    uint32_t frame_cnt = 0;
    uint32_t cpc_frames_done = (g_vgaFrameCount * 5u) / 6u;
    uint32_t fps_cnt = 0;
    uint32_t fps_t0 = time_us_32();

    while (true) {
        uint32_t cur_vga = g_vgaFrameCount;
        uint32_t target_cpc = (cur_vga * 5u) / 6u;

        if (cur_vga != last_vga) {
            last_vga = cur_vga;
            if ((++frame_cnt % 25u) == 0u) {
                gpio_xor_mask(1u << CPC_PIN_LED);
            }
            cpc_input_poll();
        }

        if (cpc_monitor_is_open()) {
            cpc_monitor_render();
            cpc_frames_done = target_cpc;
            fps_t0 = time_us_32();
            fps_cnt = 0;
            tight_loop_contents();
        } else if (cpc_config_menu_is_open()) {
            cpc_config_menu_render();
            cpc_frames_done = target_cpc;
            fps_t0 = time_us_32();
            fps_cnt = 0;
            tight_loop_contents();
        } else if (cpc_disk_ui_is_visible()) {
            cpc_disk_ui_render();
            cpc_frames_done = target_cpc;
            fps_t0 = time_us_32();
            fps_cnt = 0;
            tight_loop_contents();
        } else if (cpc_frames_done < target_cpc) {
            /* Catch up max 2 frames if behind, otherwise pace to exact 50 Hz PAL */
            if (target_cpc - cpc_frames_done > 2u) {
                cpc_frames_done = target_cpc - 1u;
            }
            cpc_engine_run_frame();
            cpc_frames_done++;
            fps_cnt++;
            uint32_t now = time_us_32();
            if ((uint32_t)(now - fps_t0) >= 1000000u) {
                g_cpc_actual_fps = fps_cnt;
                fps_cnt = 0;
                fps_t0 = now;
            }
        } else {
            tight_loop_contents();
        }
    }

    return 0;
}
