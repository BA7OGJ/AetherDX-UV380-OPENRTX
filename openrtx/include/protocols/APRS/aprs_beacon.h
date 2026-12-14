/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_BEACON_H
#define APRS_BEACON_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Maximum length of an APRS status or position comment. */
#define APRS_MAX_COMMENT_LEN 60

/** Number of selectable automatic beacon intervals. */
#define APRS_BEACON_INTERVAL_COUNT 6

/**
 * Selectable automatic beacon intervals, in minutes. A value of zero means
 * that the beacon is only sent on request.
 */
extern const uint8_t aprs_beacon_intervals[APRS_BEACON_INTERVAL_COUNT];

/**
 * Digipeater path used by an APRS beacon.
 */
enum AprsPath
{
    APRS_PATH_DIRECT = 0,         ///< No digipeater.
    APRS_PATH_WIDE1_1,            ///< WIDE1-1.
    APRS_PATH_WIDE1_1_WIDE2_1,    ///< WIDE1-1, WIDE2-1.
    APRS_PATH_COUNT               ///< Number of selectable paths.
};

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
