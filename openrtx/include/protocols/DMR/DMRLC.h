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

#ifndef PROTOCOLS_DMR_DMRLC_H
#define PROTOCOLS_DMR_DMRLC_H

#include <stdbool.h>
#include <stdint.h>

#include "protocols/DMR/dmrDefines.h"

struct DMRLC
{
    bool     PF;           ///< Protected flag.
    bool     R;            ///< Reserved flag.
    int      FLCO;         ///< Full Link Control opcode.
    uint8_t  FID;          ///< Feature identifier.
    uint8_t  options;      ///< Link control options byte.
    uint32_t srcId;        ///< Source DMR ID.
    uint32_t dstId;        ///< Destination DMR ID or talkgroup.
    uint8_t  rawData[12];  ///< Encoded LC with Reed-Solomon parity.
};

#ifdef __cplusplus
extern "C" {
#endif

/** Clear all link control fields. */
void DMRLC0(struct DMRLC *lc);

/**
 * Fill a link control with a groups or user-user call.
 *
 * @param flco: full link control opcode.
 * @param srcId: source DMR ID.
 * @param dstId: destination DMR ID or talkgroup.
 * @param lc: structure to initialise.
 */
void DMRLC3(int flco, unsigned int srcId, unsigned int dstId,
            struct DMRLC *lc);

/**
 * Parse the nine link control bytes into fields.
 *
 * @param bytes: at least nine encoded LC bytes.
 * @param lc: destination structure.
 */
void DMRLCfromBytes(const unsigned char *bytes, struct DMRLC *lc);

/**
 * Parse the 72 link control bits into fields.
 *
 * @param bits: 72 bits packed MSB first.
 * @param lc: destination structure.
 */
void DMRLCfromBits(const bool *bits, struct DMRLC *lc);

/**
 * Serialise link control fields into the nine LC bytes.
 *
 * @param bytes: destination buffer of at least nine bytes.
 * @param lc: link control to serialise.
 */
void DMRLC_getDataFromBytes(unsigned char *bytes, const struct DMRLC *lc);

/**
 * Serialise link control fields into 72 bits.
 *
 * @param bits: destination buffer of at least 72 bits.
 * @param lc: link control to serialise.
 */
void DMRLC_getDataFromBits(bool *bits, const struct DMRLC *lc);

#ifdef __cplusplus
}
#endif

#endif
