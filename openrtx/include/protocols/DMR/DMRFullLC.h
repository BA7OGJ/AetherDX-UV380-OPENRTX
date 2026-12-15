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

#ifndef PROTOCOLS_DMR_DMRFULLLC_H
#define PROTOCOLS_DMR_DMRFULLLC_H

#include "protocols/DMR/dmrDefines.h"
#include "protocols/DMR/DMRLC.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decode a full LC burst and verify its Reed-Solomon parity.
 *
 * @param data: 33-byte burst containing the LC.
 * @param type: DMR data type selecting the CRC mask.
 * @param lc: destination link control.
 * @return false for an unsupported type or a parity failure.
 */
bool DMRFullLC_decode(const unsigned char *data, unsigned char type,
                      struct DMRLC *lc);

/**
 * Encode a link control into a BPTC(196,96) burst.
 *
 * @param lc: link control to encode.
 * @param data: 33-byte burst destination.
 * @param type: DMR data type selecting the CRC mask.
 * @return false for an unsupported type.
 */
bool DMRFullLC_encode(struct DMRLC *lc, unsigned char *data,
                      unsigned char type);

#ifdef __cplusplus
}
#endif

#endif
