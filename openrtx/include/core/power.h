/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef POWER_H
#define POWER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Number of selectable transmit power levels. */
#define TX_POWER_LEVEL_COUNT 9

/**
 * Selectable transmit power levels, in milliwatts.
 *
 * The set covers the calibrated MD-UV380 range in 0.5 W steps:
 * 1 W, 1.5 W, 2 W, 2.5 W, 3 W, 3.5 W, 4 W, 4.5 W and 5 W.
 * Sub-1 W levels need board-specific calibration before they are exposed.
 */
extern const uint16_t tx_power_levels[TX_POWER_LEVEL_COUNT];

/**
 * Find the nearest selectable level to a power value.
 *
 * @param power: power in milliwatts.
 * @return index in tx_power_levels.
 */
uint8_t tx_power_levelIndex(uint32_t power);

/**
 * Step to the next or previous selectable power level.
 *
 * @param power: current power in milliwatts.
 * @param direction: +1 for the next level, any negative value for previous.
 * @return power of the new level, in milliwatts.
 */
uint32_t tx_power_step(uint32_t power, int8_t direction);

#ifdef __cplusplus
}
#endif

#endif /* POWER_H */
