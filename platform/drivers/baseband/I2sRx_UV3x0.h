/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef I2SRX_UV3X0_H
#define I2SRX_UV3X0_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Mono samples delivered in one completed I2S RX half buffer. */
#define C6000_I2S_RX_BLOCK_SAMPLES 480U

/** Sample rate of the FM receive PCM stream from the HR_C6000, in Hz. */
#define C6000_I2S_RX_SAMPLE_RATE 8000U

/**
 * Start capturing FM receive PCM from the HR_C6000 over I2S3.
 *
 * I2S3 is configured as a slave receiver, clocked by the HR_C6000. DMA1
 * Stream 0 fills two 60 ms halves of the mono receive buffer in circular
 * mode. The caller must poll c6000I2sRxRead() to consume completed blocks.
 *
 * @return 0 on success, negative errno on allocation or setup failure.
 */
int c6000I2sRxStart(void);

/**
 * Stop the I2S3 receive capture and release the DMA buffers.
 */
void c6000I2sRxStop(void);

/**
 * Read the latest completed block of FM receive PCM, if one is available.
 *
 * @param out: destination for mono 16-bit samples.
 * @param maxSamples: destination capacity; must be at least
 * C6000_I2S_RX_BLOCK_SAMPLES.
 * @return number of samples copied, zero if no new block is ready, or a
 * negative errno on invalid arguments.
 */
int c6000I2sRxRead(int16_t *out, size_t maxSamples);

#ifdef __cplusplus
}
#endif

#endif /* I2SRX_UV3X0_H */
