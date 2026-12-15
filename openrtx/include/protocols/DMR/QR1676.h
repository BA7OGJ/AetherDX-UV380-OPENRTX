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

#ifndef PROTOCOLS_DMR_QR1676_H
#define PROTOCOLS_DMR_QR1676_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Encode the seven EMB information bits as a 16-bit QR(16,7) codeword.
 *
 * The input uses bits 7 to 1 of data[0]; data[1] is ignored. The codeword is
 * written most significant byte first to data[0] and data[1].
 *
 * @param data: two-byte codeword buffer.
 */
void CQR1676_encode(unsigned char *data);

/**
 * Decode a 16-bit QR(16,7) EMB codeword.
 *
 * @param data: two-byte codeword.
 * @return corrected upper byte; bit 0 is a codeword parity bit.
 */
unsigned char CQR1676_decode(const unsigned char *data);

#ifdef __cplusplus
}
#endif

#endif
