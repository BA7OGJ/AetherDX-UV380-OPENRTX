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

#ifndef PROTOCOLS_DMR_RS129_H
#define PROTOCOLS_DMR_RS129_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Check a Reed-Solomon (12,9) LC codeword.
 *
 * @param in: 12-byte LC; bytes 9 to 11 carry the parity.
 * @return true if the parity matches bytes 0 to 8.
 */
bool RS129_check(const unsigned char *in);

/**
 * Compute Reed-Solomon (12,9) parity for an LC payload.
 *
 * @param msg: message bytes.
 * @param nbytes: message length in bytes, normally nine.
 * @param parity: four-byte destination; parity[0] to parity[2] are used.
 */
void RS129_encode(const unsigned char *msg, unsigned int nbytes,
                  unsigned char *parity);

#ifdef __cplusplus
}
#endif

#endif
