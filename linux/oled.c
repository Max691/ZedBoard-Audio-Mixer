/**
 * File: oled.c
 * Author: Max Pörner
 * Description: Drive the ZedBoard OLED through the mixer GPIO register.
 */

#include "oled.h"

#include <stdio.h>
#include <time.h>

enum {
    SDIN = 1 << 0, SCLK = 1 << 1, DATA_MODE = 1 << 2, RESET_RELEASE = 1 << 3,
    VBAT_OFF = 1 << 4, VDD_OFF = 1 << 5, OLED_WIDTH = 128
};

/**
 * Allow time for the OLED supply or reset signal to settle.
 */
static void pause_ms(long milliseconds)
{
    struct timespec delay = { .tv_sec = milliseconds / 1000, .tv_nsec = milliseconds % 1000 * 1000000 };
    nanosleep(&delay, NULL);
}

/**
 * Clock out one byte, MSB first, keeping the other pins stable.
 */
static void send_byte(const struct mixer_hw *hw, uint32_t pins, uint8_t byte)
{
    for (unsigned bit = 0x80; bit; bit >>= 1) {
        const uint32_t value = pins | ((byte & bit) ? SDIN : 0);
        mixer_write(hw, OLED_PINS, value);
        mixer_write(hw, OLED_PINS, value | SCLK);
    }
    mixer_write(hw, OLED_PINS, pins);
}

/**
 * Send a command sequence with the data pin in command mode.
 */
static void commands(const struct mixer_hw *hw, uint32_t pins, const uint8_t *bytes, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        send_byte(hw, pins, bytes[i]);
}

/**
 * Write one eight-pixel-high strip, starting in column zero.
 */
static void display_page(const struct mixer_hw *hw, unsigned page, const uint8_t *pixels)
{
    const uint8_t address[] = { (uint8_t)(0xB0 | page), 0x00, 0x10 };
    commands(hw, RESET_RELEASE, address, sizeof(address));
    for (unsigned col = 0; col < OLED_WIDTH; ++col)
        send_byte(hw, RESET_RELEASE | DATA_MODE, pixels[col]);
}

/**
 * Initialise the controller before enabling the panel supply.
 */
void oled_start(const struct mixer_hw *hw)
{
    const uint8_t setup[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x1F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
        0x20, 0x02, 0xA1, 0xC8, 0xDA, 0x02, 0x81, 0x3F, 0xD9, 0xF1,
        0xDB, 0x40, 0xA4, 0xA6
    };
    const uint8_t blank[OLED_WIDTH] = {0};
    mixer_write(hw, OLED_PINS, VBAT_OFF | VDD_OFF);
    pause_ms(100);
    mixer_write(hw, OLED_PINS, VBAT_OFF | RESET_RELEASE);
    pause_ms(2);
    mixer_write(hw, OLED_PINS, VBAT_OFF);
    pause_ms(2);
    mixer_write(hw, OLED_PINS, VBAT_OFF | RESET_RELEASE);
    commands(hw, VBAT_OFF | RESET_RELEASE, setup, sizeof(setup));
    mixer_write(hw, OLED_PINS, RESET_RELEASE);
    pause_ms(100);
    for (unsigned page = 0; page < 4; ++page)
        display_page(hw, page, blank);
    send_byte(hw, RESET_RELEASE, 0xAF);
}

/**
 * Render a line of status text and clear any trailing columns.
 */
static void text_page(const struct mixer_hw *hw, unsigned page, const char *text)
{
    /* Five columns for each character used by the status screen. */
    static const uint8_t glyphs[][5] = {
        ['0' - '0'] = {0x3E, 0x51, 0x49, 0x45, 0x3E},
        ['1' - '0'] = {0, 0x42, 0x7F, 0x40, 0},
        ['2' - '0'] = {0x42, 0x61, 0x51, 0x49, 0x46},
        ['3' - '0'] = {0x21, 0x41, 0x45, 0x4B, 0x31},
        ['4' - '0'] = {0x18, 0x14, 0x12, 0x7F, 0x10},
        ['5' - '0'] = {0x27, 0x45, 0x45, 0x45, 0x39},
        ['6' - '0'] = {0x3C, 0x4A, 0x49, 0x49, 0x30},
        ['7' - '0'] = {1, 0x71, 9, 5, 3},
        ['8' - '0'] = {0x36, 0x49, 0x49, 0x49, 0x36},
        ['9' - '0'] = {6, 0x49, 0x49, 0x29, 0x1E},
        ['A' - '0'] = {0x7E, 0x11, 0x11, 0x11, 0x7E},
        ['B' - '0'] = {0x7F, 0x49, 0x49, 0x49, 0x36},
        ['C' - '0'] = {0x3E, 0x41, 0x41, 0x41, 0x22},
        ['D' - '0'] = {0x7F, 0x41, 0x41, 0x22, 0x1C},
        ['E' - '0'] = {0x7F, 0x49, 0x49, 0x49, 0x41},
        ['F' - '0'] = {0x7F, 9, 9, 9, 1},
        ['G' - '0'] = {0x3E, 0x41, 0x49, 0x49, 0x7A},
        ['I' - '0'] = {0, 0x41, 0x7F, 0x41, 0},
        ['L' - '0'] = {0x7F, 0x40, 0x40, 0x40, 0x40},
        ['N' - '0'] = {0x7F, 4, 8, 0x10, 0x7F},
        ['O' - '0'] = {0x3E, 0x41, 0x41, 0x41, 0x3E},
        ['P' - '0'] = {0x7F, 9, 9, 9, 6},
        ['T' - '0'] = {1, 1, 0x7F, 1, 1},
        ['U' - '0'] = {0x3F, 0x40, 0x40, 0x40, 0x3F},
        ['V' - '0'] = {0x1F, 0x20, 0x40, 0x20, 0x1F},
        ['X' - '0'] = {0x63, 0x14, 8, 0x14, 0x63},
        ['Z' - '0'] = {0x61, 0x51, 0x49, 0x45, 0x43}
    };
    uint8_t pixels[OLED_WIDTH] = {0};
    for (unsigned i = 0; text[i] && i < OLED_WIDTH / 6; ++i) {
        if (text[i] >= '0' && text[i] <= 'Z') {
            for (unsigned col = 0; col < 5; ++col)
                pixels[i * 6 + col] = glyphs[text[i] - '0'][col];
        }
    }
    display_page(hw, page, pixels);
}

/**
 * Show both source settings and the FPGA playback state.
 */
void oled_status(const struct mixer_hw *hw, uint32_t line, uint32_t udp, uint32_t status)
{
    char text[24];
    text_page(hw, 0, "ZED AUDIO");
    snprintf(text, sizeof(text), "LINE G%03u BAND %u", line & CONTROL_GAIN_MASK, line >> CONTROL_BANDS_SHIFT);
    text_page(hw, 1, text);
    snprintf(text, sizeof(text), "UDP  G%03u BAND %u", udp & CONTROL_GAIN_MASK, udp >> CONTROL_BANDS_SHIFT);
    text_page(hw, 2, text);
    text_page(hw, 3, status & FIFO_PLAYING ? "UDP ACTIVE" : "UDP IDLE");
}

/**
 * Turn off the panel supply before removing logic power.
 */
void oled_stop(const struct mixer_hw *hw)
{
    send_byte(hw, RESET_RELEASE, 0xAE);
    mixer_write(hw, OLED_PINS, RESET_RELEASE | VBAT_OFF);
    pause_ms(100);
    mixer_write(hw, OLED_PINS, VBAT_OFF | VDD_OFF);
}
