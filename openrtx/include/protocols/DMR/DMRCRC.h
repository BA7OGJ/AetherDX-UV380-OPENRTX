/*
 * SPDX-FileCopyrightText: Copyright (C)2019-2020 Roger Clark VK3KYY / G4KYF
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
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
#ifndef PROTOCOLS_DMR_DMRCRC_H
#define PROTOCOLS_DMR_DMRCRC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Check the five-bit CRC carried by a 72-bit LC payload.
 *
 * @param in: 72 bits packed MSB first.
 * @param tcrc: received five-bit CRC value.
 * @return true if tcrc matches the computed CRC.
 */
bool DMRCRC_checkFiveBit(bool *in, unsigned int tcrc);

/**
 * Compute the five-bit CRC of a 72-bit LC payload.
 *
 * @param in: 72 bits packed MSB first.
 * @param tcrc: destination for the five-bit CRC value.
 */
void DMRCRC_encodeFiveBit(const bool *in, unsigned int *tcrc);

/**
 * Append the reflected CCITT-16 CRC over the last two buffer bytes.
 *
 * @param in: data followed by two free bytes for the CRC.
 * @param length: total buffer length in bytes.
 */
void DMRCRC_addCCITT161(unsigned char *in, unsigned int length);

/**
 * Append the non-reflected CCITT-16 CRC over the last two buffer bytes.
 *
 * @param in: data followed by two free bytes for the CRC.
 * @param length: total buffer length in bytes.
 */
void DMRCRC_addCCITT162(unsigned char *in, unsigned int length);

/**
 * Check the reflected CCITT-16 CRC stored in the last two buffer bytes.
 *
 * @param in: data followed by the CRC.
 * @param length: total buffer length in bytes.
 * @return true if the CRC is valid.
 */
bool DMRCRC_checkCCITT161(const unsigned char *in, unsigned int length);

/**
 * Check the non-reflected CCITT-16 CRC stored in the last two buffer bytes.
 *
 * @param in: data followed by the CRC.
 * @param length: total buffer length in bytes.
 * @return true if the CRC is valid.
 */
bool DMRCRC_checkCCITT162(const unsigned char *in, unsigned int length);

/**
 * Compute the DMR eight-bit CRC over a byte buffer.
 *
 * @param in: input bytes.
 * @param length: input length in bytes.
 * @return computed CRC-8 value.
 */
unsigned char DMRCRC_crc8(const unsigned char *in, unsigned int length);

#ifdef __cplusplus
}
#endif

#endif
