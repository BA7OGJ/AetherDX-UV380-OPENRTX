/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_KISS_TNC_H
#define APRS_KISS_TNC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Maximum AX.25 frame length, FCS excluded, in either direction. */
#define APRS_KISS_MAX_FRAME 314U

/**
 * Select whether the USB serial port is used as a KISS TNC.
 *
 * Changing the selection discards both frame queues. Frames are only
 * accepted while the port is active.
 *
 * @param active: true when the serial worker is in KISS mode.
 */
void aprsKissPortSetActive(bool active);

/**
 * Tell whether the USB serial port is currently active as a KISS TNC.
 *
 * @return true while the KISS port is active.
 */
bool aprsKissPortActive(void);

/**
 * Queue a frame received from the KISS host for radio transmission.
 *
 * The frame is the AX.25 frame without frame check sequence, as carried in
 * KISS data frames on port 0.
 *
 * @param frame: frame bytes.
 * @param len: number of frame bytes.
 * @return true if the frame was queued, false if the port is inactive, the
 * frame is invalid or the queue is full.
 */
bool aprsKissPushTxFrame(const uint8_t *frame, size_t len);

/**
 * Take one frame queued by the KISS host, if any.
 *
 * @param frame: destination buffer of at least APRS_KISS_MAX_FRAME bytes.
 * @param len: receives the number of bytes copied.
 * @return true if a frame was copied, false if the queue is empty or the
 * port is inactive.
 */
bool aprsKissPopTxFrame(uint8_t *frame, size_t *len);

/**
 * Queue one radio-received AX.25 frame for the KISS host.
 *
 * @param frame: frame bytes without frame check sequence.
 * @param len: number of frame bytes.
 * @return true if the frame was queued, false if the port is inactive, the
 * frame is invalid or the queue is full.
 */
bool aprsKissPushRxFrame(const uint8_t *frame, size_t len);

/**
 * Take one received AX.25 frame for sending to the KISS host.
 *
 * @param frame: destination buffer of at least APRS_KISS_MAX_FRAME bytes.
 * @param len: receives the number of bytes copied.
 * @return true if a frame was copied, false if the queue is empty or the
 * port is inactive.
 */
bool aprsKissPopRxFrame(uint8_t *frame, size_t *len);

#ifdef __cplusplus
}
#endif

#endif // APRS_KISS_TNC_H
