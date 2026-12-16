/**
 * File: mixer_hw.h
 * Author: Max Pörner
 * Description: Register offsets and control bits shared with mixer_axi.
 */

#ifndef MIXER_HW_H
#define MIXER_HW_H

#include <stdbool.h>
#include <stdint.h>

enum mixer_register {
    MIXER_ID = 0x00, FIFO_DATA = 0x04, FIFO_LEVEL = 0x08, FIFO_UNDERRUNS = 0x0C,
    FIFO_OVERFLOWS = 0x10, FIFO_CLEAR = 0x14, LINE_CONTROL = 0x18, UDP_CONTROL = 0x1C,
    OLED_PINS = 0x20, LINE_LEFT = 0x24, LINE_RIGHT = 0x28, SAMPLE_COUNT = 0x2C,
    ECHO_CONTROL = 0x30
};
enum {
    MIXER_ID_V1 = 0x4D495801, MIXER_ID_V2 = 0x4D495802,
    CONTROL_BANDS_SHIFT = 9, CONTROL_GAIN_MASK = 0x1FF,
    GAIN_UNITY = 256, ALL_BANDS = 7, FIFO_LEVEL_MASK = 0xFFFF, FIFO_TARGET = 2048
};
#define FIFO_PLAYING UINT32_C(0x80000000)

struct mixer_hw {
    volatile uint32_t *registers;
    int fd;
    bool has_echo;
};

int mixer_open(struct mixer_hw *hw);
void mixer_close(struct mixer_hw *hw);
uint32_t mixer_read(const struct mixer_hw *hw, enum mixer_register reg);
void mixer_write(const struct mixer_hw *hw, enum mixer_register reg, uint32_t value);

#endif
