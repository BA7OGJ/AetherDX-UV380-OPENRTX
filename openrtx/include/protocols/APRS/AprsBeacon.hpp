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
 * @return true on success, false on invalid arguments.
 */
bool buildStatusBeacon(Ax25Frame &frame, const char *callsign,
                       const uint8_t ssid, const char *text);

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
