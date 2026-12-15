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
#ifndef PROTOCOLS_DMR_BPTC19696_H
#define PROTOCOLS_DMR_BPTC19696_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decode a 33-byte DMR burst into the 96-bit BPTC(196,96) payload.
 *
 * @param in: 33-byte on-air burst, first bit in the MSB of byte 0.
 * @param out: 12-byte buffer receiving the 96 payload bits.
 */
void BPTC19696_decode(const unsigned char *in, unsigned char *out);

/**
 * Encode 96 bits of BPTC(196,96) payload into a 33-byte DMR burst.
 *
 * @param in: 12-byte payload buffer.
 * @param out: 33-byte burst buffer; sync bytes 13 to 19 are left untouched.
 */
void BPTC19696_encode(const unsigned char *in, unsigned char *out);

/** Clear the BPTC encoder/decoder scratch buffers. */
void BPTC19696_init(void);

#ifdef __cplusplus
}
#endif

#endif
