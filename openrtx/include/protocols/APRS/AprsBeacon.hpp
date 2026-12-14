/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRSBEACON_HPP
#define APRSBEACON_HPP

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/APRS/Ax25Frame.hpp"
#include "protocols/APRS/aprs_beacon.h"

namespace aprs
{

/**
 * Build an APRS status beacon, which carries a free text comment instead of a
 * position, into an AX.25 frame.
 *
 * The frame is addressed to APRS, sourced from the given callsign and SSID and
 * routed through WIDE1-1. The information field is made of the APRS data type
 * identifier for status reports, '>', followed by the given text.
 *
 * @param frame: frame to be filled.
 * @param callsign: source callsign, at most six characters.
 * @param ssid: source SSID, in range 0 - 15.
 * @param text: status text, at most 60 characters.
 * @param path: digipeater path, one of the AprsPath values.
 * @return true on success, false on invalid arguments.
 */
bool buildStatusBeacon(Ax25Frame &frame, const char *callsign,
                       const uint8_t ssid, const char *text,
                       const uint8_t path = APRS_PATH_WIDE1_1);

/**
 * Build an APRS position beacon, carrying latitude, longitude and a free text
 * comment, into an AX.25 frame.
 *
 * The frame is addressed to APRS, sourced from the given callsign and SSID and
 * routed through WIDE1-1. The information field uses the uncompressed APRS
 * position format, without timestamp, e.g. "!3954.74N/11623.83E>OpenRTX".
 *
 * @param frame: frame to be filled.
 * @param callsign: source callsign, at most six characters.
 * @param ssid: source SSID, in range 0 - 15.
 * @param latitude: latitude in millionths of a degree, positive north, in
 * range -90000000 to 90000000.
 * @param longitude: longitude in millionths of a degree, positive east, in
 * range -180000000 to 180000000.
 * @param comment: free text comment appended to the position.
 * @param path: digipeater path, one of the AprsPath values.
 * @return true on success, false on invalid arguments.
 */
bool buildPositionBeacon(Ax25Frame &frame, const char *callsign,
                         const uint8_t ssid, const int32_t latitude,
                         const int32_t longitude, const char *comment,
                         const uint8_t path = APRS_PATH_WIDE1_1);

/**
 * Request the transmission of one beacon.
 *
 * The request is picked up by the rtx thread, which owns the radio and the
 * transmitter, so that the user interface never touches the radio directly.
 */
void requestBeacon();

/**
 * Consume a pending beacon request.
 *
 * @return true if a request was pending, false otherwise.
 */
bool takeBeaconRequest();

} // namespace aprs

#endif // APRSBEACON_HPP
