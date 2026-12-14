/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/AprsBeacon.hpp"
#include "protocols/APRS/aprs_beacon.h"
#include <cstring>

namespace aprs
{

namespace
{

/** Pending beacon request, set by the user interface, read by the rtx thread. */
volatile bool beaconRequest = false;

/** Maximum length of the status text. */
constexpr size_t MAX_STATUS_TEXT = 60;

} // namespace

bool buildStatusBeacon(Ax25Frame &frame, const char *callsign,
                       const uint8_t ssid, const char *text)
{
    if ((callsign == nullptr) || (text == nullptr))
        return false;

    if (strlen(text) > MAX_STATUS_TEXT)
        return false;

    frame.reset();

    if (frame.setDestination("APRS", 0) == false)
        return false;

    if (frame.setSource(callsign, ssid) == false)
        return false;

    if (frame.addDigipeater("WIDE1", 1) == false)
        return false;

    char info[MAX_STATUS_TEXT + 2];
    info[0] = '>';
    strcpy(&info[1], text);

    return frame.setInfo(info);
}

void requestBeacon()
{
    beaconRequest = true;
}

bool takeBeaconRequest()
{
    if (beaconRequest == false)
        return false;

    beaconRequest = false;
    return true;
}

} // namespace aprs

extern "C" void aprs_requestBeacon(void)
{
    aprs::requestBeacon();
}
