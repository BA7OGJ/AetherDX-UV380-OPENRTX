/*
 * SPDX-FileCopyrightText: Copyright (C) 2015,2016 by Jonathan Naylor G4KLX
 * SPDX-FileCopyrightText: Copyright (C) 2015,2016 by Roger Clark VK3KYY / G4KYF
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *   Ported to OpenGD77 by Roger Clark VK3KYY / G4KYF
 *
 *   This program is free software; you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation; either version 2 of the License, or
 *   (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with this program; if not, write to the Free Software
 *   Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */

#ifndef PROTOCOLS_DMR_DMRUTILS_H
#define PROTOCOLS_DMR_DMRUTILS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Expand a byte into eight bits, most significant bit first.
 *
 * @param byte: input byte.
 * @param bits: destination for eight bits.
 */
void dmrUtils_byteToBitsBE(unsigned char byte, bool *bits);

/**
 * Expand a byte into eight bits, least significant bit first.
 *
 * @param byte: input byte.
 * @param bits: destination for eight bits.
 */
void dmrUtils_byteToBitsLE(unsigned char byte, bool *bits);

/**
 * Pack eight bits, most significant bit first, into a byte.
 *
 * @param bits: eight input bits.
 * @param out: destination byte.
 */
void dmrUtils_bitsToByteBE(const bool *bits, uint8_t *out);

/**
 * Pack eight bits, least significant bit first, into a byte.
 *
 * @param bits: eight input bits.
 * @param out: destination byte.
 */
void dmrUtils_bitsToByteLE(const bool *bits, uint8_t *out);

/**
 * Count differing bits between two byte buffers.
 *
 * @param bytes1: first buffer.
 * @param bytes2: second buffer.
 * @param length: number of bytes to compare.
 * @return Hamming distance in bits.
 */
unsigned int dmrUtils_compare(const unsigned char *bytes1,
                              const unsigned char *bytes2,
                              unsigned int length);

#ifdef __cplusplus
}
#endif

#endif
