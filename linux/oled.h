/**
 * File: oled.h
 * Author: Max Pörner
 * Description: Power and status display functions for the OLED.
 */

#ifndef OLED_H
#define OLED_H

#include "mixer_hw.h"

void oled_start(const struct mixer_hw *hw);
void oled_status(const struct mixer_hw *hw, uint32_t line, uint32_t udp, uint32_t status);
void oled_stop(const struct mixer_hw *hw);

#endif
