/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/power.h"

const uint16_t tx_power_levels[TX_POWER_LEVEL_COUNT] = { 1000, 1500, 2000,
                                                         2500, 3000, 3500,
                                                         4000, 4500, 5000 };

uint8_t tx_power_levelIndex(uint32_t power)
{
    uint8_t best = 0;
    uint32_t bestDelta = UINT32_MAX;

    for (uint8_t i = 0; i < TX_POWER_LEVEL_COUNT; i++) {
        const uint32_t level = tx_power_levels[i];
        const uint32_t delta = (power > level) ? (power - level) :
                                                 (level - power);
        if (delta < bestDelta) {
            bestDelta = delta;
            best = i;
        }
    }

    return best;
}

uint32_t tx_power_step(uint32_t power, int8_t direction)
{
    uint8_t index = tx_power_levelIndex(power);

    if (direction > 0)
        index = (uint8_t)((index + 1) % TX_POWER_LEVEL_COUNT);
    else
        index = (uint8_t)((index + TX_POWER_LEVEL_COUNT - 1)
                          % TX_POWER_LEVEL_COUNT);

    return tx_power_levels[index];
}
