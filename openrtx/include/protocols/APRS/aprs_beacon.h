/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_BEACON_H
#define APRS_BEACON_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Request the transmission of one APRS beacon.
 *
 * This is the C entry point used by the user interface: the request is queued
 * and served by the rtx thread, which owns the radio and the transmitter.
 */
void aprs_requestBeacon(void);

#ifdef __cplusplus
}
#endif

#endif /* APRS_BEACON_H */
