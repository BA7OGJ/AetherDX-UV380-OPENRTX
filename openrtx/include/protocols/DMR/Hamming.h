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

#ifndef PROTOCOLS_DMR_HAMMING_H
#define PROTOCOLS_DMR_HAMMING_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Encode Hamming (15,11,3) variant 1 in place. */
void Hamming_encode15113_1(bool *d);
/** Decode Hamming (15,11,3) variant 1; returns true on a correction. */
bool Hamming_decode15113_1(bool *d);

/** Encode Hamming (15,11,3) variant 2 in place. */
void Hamming_encode15113_2(bool *d);
/** Decode Hamming (15,11,3) variant 2; returns true on a correction. */
bool Hamming_decode15113_2(bool *d);

/** Encode Hamming (13,9,3) in place. */
void Hamming_encode1393(bool *d);
/** Decode Hamming (13,9,3); returns true on a correction. */
bool Hamming_decode1393(bool *d);

/** Encode Hamming (10,6,3) in place. */
void Hamming_encode1063(bool *d);
/** Decode Hamming (10,6,3); returns true on a correction. */
bool Hamming_decode1063(bool *d);

/** Encode Hamming (16,11,4) in place. */
void Hamming_encode16114(bool *d);
/**
 * Decode Hamming (16,11,4); returns true if valid or corrected, false on an
 * unrecoverable error.
 */
bool Hamming_decode16114(bool *d);

/** Encode Hamming (17,12,3) in place. */
void Hamming_encode17123(bool *d);
/**
 * Decode Hamming (17,12,3); returns true if valid or corrected, false on an
 * unrecoverable error.
 */
bool Hamming_decode17123(bool *d);

#ifdef __cplusplus
}
#endif

#endif
