/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/AprsBeacon.hpp"
#include "protocols/APRS/aprs_beacon.h"
#include <cstdio>
#include <cstring>

namespace aprs
{

/** Pending beacon request, set by the user interface, read by the rtx thread. */
static volatile bool beaconRequest = false;

/** Maximum length of the status text. */
static constexpr size_t MAX_STATUS_TEXT = APRS_MAX_COMMENT_LEN;

/** Largest absolute latitude, in millionths of a degree. */
static constexpr int32_t MAX_LATITUDE = 90000000;

/** Largest absolute longitude, in millionths of a degree. */
static constexpr int32_t MAX_LONGITUDE = 180000000;

/**
 * Format a coordinate given in millionths of a degree as an APRS latitude
 * ("DDMM.mm") or longitude ("DDDMM.mm") string.
 *
 * @param out: destination buffer.
 * @param outSize: destination buffer size.
 * @param coord: coordinate in millionths of a degree.
 * @param degDigits: 2 for latitude, 3 for longitude.
 * @return number of characters written, zero on error.
 */
static size_t formatCoord(char *out, const size_t outSize, const int32_t coord,
                   const unsigned degDigits)
{
    const uint32_t absCoord = (coord < 0)
                                ? (0U - static_cast< uint32_t >(coord))
                                : static_cast< uint32_t >(coord);
    uint32_t deg = absCoord / 1000000U;
    uint32_t rem = absCoord % 1000000U;

    /* Minutes in hundredths, rounded to nearest. */
    uint32_t min100 = (rem * 6U + 500U) / 1000U;

    if (min100 >= 6000U)
    {
        deg += 1;
        min100 -= 6000U;
    }

    int ret = sniprintf(out, outSize, "%0*lu%02lu.%02lu", (int) degDigits,
                       (unsigned long) deg, (unsigned long) (min100 / 100U),
                       (unsigned long) (min100 % 100U));

    if ((ret < 0) || (static_cast< size_t >(ret) >= outSize))
        return 0;

    return static_cast< size_t >(ret);
}

/**
 * Append the digipeater addresses selected by an APRS path setting.
 *
 * @param frame: frame to be filled.
 * @param path: digipeater path, one of the AprsPath values.
 * @return true on success, false on invalid arguments.
 */
static bool addPath(Ax25Frame &frame, const uint8_t path)
{
    switch(path)
    {
        case APRS_PATH_DIRECT:
            return true;

        case APRS_PATH_WIDE1_1:
            return frame.addDigipeater("WIDE1", 1);

        case APRS_PATH_WIDE1_1_WIDE2_1:
            if (frame.addDigipeater("WIDE1", 1) == false)
                return false;
            return frame.addDigipeater("WIDE2", 1);

        default:
            return false;
    }
}

bool buildStatusBeacon(Ax25Frame &frame, const char *callsign,
                       const uint8_t ssid, const char *text,
                       const uint8_t path)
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

    if (addPath(frame, path) == false)
        return false;

    char info[MAX_STATUS_TEXT + 2];
    info[0] = '>';
    strcpy(&info[1], text);

    return frame.setInfo(info);
}

bool buildPositionBeacon(Ax25Frame &frame, const char *callsign,
                         const uint8_t ssid, const int32_t latitude,
                         const int32_t longitude, const char *comment,
                         const uint8_t path)
{
    if ((callsign == nullptr) || (comment == nullptr))
        return false;

    if (strlen(comment) > MAX_STATUS_TEXT)
        return false;

    if ((latitude < -MAX_LATITUDE) || (latitude > MAX_LATITUDE) ||
        (longitude < -MAX_LONGITUDE) || (longitude > MAX_LONGITUDE))
        return false;

    frame.reset();

    if (frame.setDestination("APRS", 0) == false)
        return false;

    if (frame.setSource(callsign, ssid) == false)
        return false;

    if (addPath(frame, path) == false)
        return false;

    char lat[12];
    char lon[12];

    if ((formatCoord(lat, sizeof(lat), latitude, 2) == 0) ||
        (formatCoord(lon, sizeof(lon), longitude, 3) == 0))
        return false;

    char info[MAX_STATUS_TEXT + 32];
    sniprintf(info, sizeof(info), "!%s%c/%s%c>%s", lat,
             (latitude < 0) ? 'S' : 'N', lon, (longitude < 0) ? 'W' : 'E',
             comment);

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

extern "C" const uint8_t
aprs_beacon_intervals[APRS_BEACON_INTERVAL_COUNT] =
{
    0, 1, 2, 5, 10, 30
};
