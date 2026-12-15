/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * New implementation of the bit-packing helpers declared in dmrUtils.h.
 * The OpenGD77 hotspot/dmrUtils.c is licensed GPL-2.0-only and was not
 * copied into AetherDX.
 */

#include "protocols/DMR/dmrUtils.h"

void dmrUtils_byteToBitsBE(unsigned char byte, bool *bits)
{
    for (unsigned int i = 0U; i < 8U; i++) {
        bits[i] = ((byte >> (7U - i)) & 0x01U) == 0x01U;
    }
}

void dmrUtils_byteToBitsLE(unsigned char byte, bool *bits)
{
    for (unsigned int i = 0U; i < 8U; i++) {
        bits[i] = ((byte >> i) & 0x01U) == 0x01U;
    }
}

void dmrUtils_bitsToByteBE(const bool *bits, uint8_t *out)
{
    uint8_t value = 0U;

    for (unsigned int i = 0U; i < 8U; i++) {
        value = (uint8_t)((value << 1) | (bits[i] ? 0x01U : 0x00U));
    }

    *out = value;
}

void dmrUtils_bitsToByteLE(const bool *bits, uint8_t *out)
{
    uint8_t value = 0U;

    for (unsigned int i = 0U; i < 8U; i++) {
        value |= (uint8_t)(bits[i] ? (0x01U << i) : 0x00U);
    }

    *out = value;
}

unsigned int dmrUtils_compare(const unsigned char *bytes1,
                              const unsigned char *bytes2,
                              unsigned int length)
{
    unsigned int diffs = 0U;

    for (unsigned int i = 0U; i < length; i++) {
        uint8_t value = (uint8_t)(bytes1[i] ^ bytes2[i]);

        while (value != 0U) {
            value &= (uint8_t)(value - 1U);
            diffs++;
        }
    }

    return diffs;
}
