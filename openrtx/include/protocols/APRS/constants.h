/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_CONSTANTS_H
#define APRS_CONSTANTS_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstddef>
#include <cstdint>

namespace aprs
{

/** Baseband sample rate used by the AFSK receiver, in Hz. */
constexpr uint32_t APRS_SAMPLE_RATE = 9600;

/** AFSK symbol rate, in symbols per second. */
constexpr uint32_t APRS_SYMBOL_RATE = 1200;

/** Number of samples in a suggested receive block (30 ms at 9600 Hz). */
constexpr size_t APRS_BUF_SIZE = 288;

/** Size of one encoded AX.25 address, in bytes. */
constexpr size_t APRS_ADDRESS_SIZE = 7;

/** Maximum number of addresses in an AX.25 frame, digipeaters included. */
constexpr size_t APRS_MAX_ADDRESSES = 8;

/** Maximum length of an APRS information field, in bytes. */
constexpr size_t APRS_MAX_INFO = 256;

/** Maximum size of an AX.25 frame, frame check sequence included. */
constexpr size_t APRS_PACLEN = (APRS_MAX_ADDRESSES * APRS_ADDRESS_SIZE) + 2
                             + APRS_MAX_INFO;

} // namespace aprs

#endif /* APRS_CONSTANTS_H */
