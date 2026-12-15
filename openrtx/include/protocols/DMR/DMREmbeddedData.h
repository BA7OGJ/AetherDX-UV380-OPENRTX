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

#ifndef PROTOCOLS_DMR_DMREMBEDDED_DATA_H
#define PROTOCOLS_DMR_DMREMBEDDED_DATA_H

#include <stdbool.h>

#include "protocols/DMR/DMRLC.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Store a link control and prepare its four embedded fragments.
 *
 * @param lc: link control to embed.
 */
void DMREmbeddedData_setLC(const struct DMRLC *lc);

/**
 * Extract one embedded fragment into a 33-byte DMR frame.
 *
 * @param data: destination frame; bytes 14 to 18 are filled.
 * @param n: fragment sequence number from 1 to 4.
 * @return LCSS value for the fragment, or zero for an invalid n.
 */
unsigned char DMREmbeddedData_getData(unsigned char *data, unsigned char n);

/**
 * Clear the embedded LC buffers and validity flag. Collection state is reset
 * separately by DMREmbeddedData_reset().
 */
void DMREmbeddedData_initEmbeddedDataBuffers(void);

/**
 * Add one embedded fragment and decode the LC once all four are present.
 *
 * @param data: 33-byte DMR frame containing the fragment.
 * @param lcss: embedded LC signalling sequence from the EMB.
 * @return true when this call completes and validates an embedded LC.
 */
bool DMREmbeddedData_addData(const unsigned char *data, unsigned char lcss);

/**
 * Get the last complete embedded LC.
 *
 * @param lc: destination link control.
 * @return false when no valid embedded LC is available or its FLCO is
 * unsupported.
 */
bool DMREmbeddedData_getLC(struct DMRLC *lc);

/** Return the FLCO of the last embedded LC. */
int DMREmbeddedData_getFLCO(void);

/**
 * Copy the 72-bit embedded LC payload into nine bytes.
 *
 * @param data: destination buffer of at least nine bytes.
 * @return false when no valid embedded LC is available.
 */
bool DMREmbeddedData_getRawData(unsigned char *data);

/** Return true when the embedded LC buffer holds a valid LC. */
bool DMREmbeddedData_isValid(void);

/** Reset the embedded LC collection state and validity flag. */
void DMREmbeddedData_reset(void);

#ifdef __cplusplus
}
#endif

#endif
