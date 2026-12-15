/*
 * SPDX-FileCopyrightText: Copyright (C) 2015,2016 by Jonathan Naylor G4KLX
 * SPDX-FileCopyrightText: Copyright (C) 2015,2016 by Roger Clark VK3KYY / G4KYF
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

#ifndef PROTOCOLS_DMR_DMRSHORTLC_H
#define PROTOCOLS_DMR_DMRSHORTLC_H

#include "protocols/DMR/dmrDefines.h"
#include "protocols/DMR/DMRLC.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decode a 72-bit short LC burst into its 36 information bits.
 *
 * @param in: nine-byte encoded short LC.
 * @param out: five-byte destination with the top nibble cleared.
 * @return false if a column parity check fails.
 */
bool DMRShortLC_decode(const unsigned char *in, unsigned char *out);

/**
 * Encode 36 short LC information bits into a 72-bit burst.
 *
 * @param in: five-byte input with the top nibble ignored.
 * @param out: nine-byte encoded short LC destination.
 */
void DMRShortLC_encode(const unsigned char *in, unsigned char *out);

#ifdef __cplusplus
}
#endif

#endif
