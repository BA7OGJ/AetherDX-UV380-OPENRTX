/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_DEBUG_H
#define APRS_DEBUG_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Start the APRS USB debug thread.
 *
 * The thread polls the USB virtual COM port for the "APRS?" snapshot and
 * "APRSRST" reset commands. When CONFIG_DMR is defined it also handles the
 * "DMR?" snapshot and "DMRRST" reset commands. It never blocks the rtx or UI
 * threads.
 */
void aprsDebugInit(void);

/**
 * Publish whether the APRS receive worker thread was started.
 *
 * @param started: true once the worker thread exists.
 */
void aprsDebugPublishRxThread(bool started);

/**
 * Publish whether the APRS receive worker is currently requested.
 *
 * @param want: true while the receiver should be active.
 */
void aprsDebugPublishRxWant(bool want);

/**
 * Publish the APRS receive worker audio stream and path state.
 *
 * @param stream: audio stream identifier, negative when closed.
 * @param path: audio path identifier, negative when closed.
 * @param pathStatus: audio path status, negative when no path exists.
 */
void aprsDebugPublishRxStream(int32_t stream, int32_t path,
                              int32_t pathStatus);

/** Record one APRS receive audio open failure. */
void aprsDebugPublishRxOpenError(void);

/** Record one APRS receive audio read failure. */
void aprsDebugPublishRxReadError(void);

/**
 * Publish statistics of one received audio block.
 *
 * @param samples: number of samples in the block.
 * @param min: minimum sample value in the block.
 * @param max: maximum sample value in the block.
 * @param rms: root mean square of the block, 0 to 32767.
 * @param carrier: true if the demodulator currently detects a carrier.
 */
void aprsDebugPublishRxBlock(uint32_t samples, int16_t min, int16_t max,
                             int16_t rms, bool carrier);

/** Record one decoded APRS packet. */
void aprsDebugPublishRxPacket(void);

/** Clear the APRS receive store and the debug counters. */
void aprsDebugReset(void);

#ifdef __cplusplus
}
#endif

#endif /* APRS_DEBUG_H */
