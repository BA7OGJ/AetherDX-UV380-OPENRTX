/*
 * SPDX-FileCopyrightText: Copyright (C) 2015 by Jonathan Naylor G4KLX
 * SPDX-FileCopyrightText: Copyright (C) 2015,2016 by Roger Clark VK3KYY / G4KYF
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *   Ported to OpenGD77 by Roger Clark VK3KYY / G4KYF
 *   Note.
 *   This file is from MMDVM_HS not MMDVMHost.
 *   It seems to be a modified version of CDMRSlot in MMDVMHost where external
 *   references to the encoding table etc have been combined inside this file.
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

#ifndef PROTOCOLS_DMR_DMRSLOTTYPE_H
#define PROTOCOLS_DMR_DMRSLOTTYPE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decode the Golay-protected slot type from a DMR burst.
 *
 * @param frame: 33-byte burst containing the slot type.
 * @param colorCode: destination for the four-bit colour code.
 * @param dataType: destination for the four-bit data type.
 */
void DMRSlotType_decode(const uint8_t *frame, uint32_t *colorCode,
                        uint32_t *dataType);

/**
 * Encode the slot type into a DMR burst.
 *
 * @param colorCode: four-bit colour code.
 * @param dataType: four-bit data type.
 * @param frame: 33-byte burst destination.
 */
void DMRSlotType_encode(uint32_t colorCode, uint32_t dataType,
                        uint8_t *frame);

#ifdef __cplusplus
}
#endif

#endif
