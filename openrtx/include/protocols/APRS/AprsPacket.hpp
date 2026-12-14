/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_PACKET_HPP
#define APRS_PACKET_HPP

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstdint>
#include "protocols/APRS/constants.h"

namespace aprs
{

/**
 * Decoded APRS packet.
 *
 * The callsigns and the information field are NUL terminated strings. The
 * latitude and longitude are only meaningful when position is true.
 */
struct AprsPacket
{
    int32_t latitude;              ///< Latitude in microdegrees, north positive.
    int32_t longitude;             ///< Longitude in microdegrees, east positive.
    char info[APRS_MAX_INFO + 1];  ///< Information field, NUL terminated.
    char source[7];                ///< Source callsign, NUL terminated.
    char destination[7];           ///< Destination callsign, NUL terminated.
    uint16_t infoLen;              ///< Information field length, in bytes.
    uint8_t sourceSsid;            ///< Source SSID, in range 0 - 15.
    uint8_t destinationSsid;       ///< Destination SSID, in range 0 - 15.
    bool position;                 ///< True if a position report was parsed.
    bool status;                   ///< True if a status report was parsed.
    bool hasTimestamp;             ///< True if the position had a timestamp.
};

} // namespace aprs

#endif // APRS_PACKET_HPP
