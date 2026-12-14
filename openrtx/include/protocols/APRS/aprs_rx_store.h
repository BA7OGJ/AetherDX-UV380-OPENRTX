/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_RX_STORE_H
#define APRS_RX_STORE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Number of received packets kept for the user interface. */
#define APRS_RX_STORE_SIZE 4

/** Size of the source callsign buffer, including SSID and terminator. */
#define APRS_RX_SOURCE_LEN 10

/** Size of the received information field buffer. */
#define APRS_RX_INFO_LEN 256

/**
 * One received APRS packet, in the form shown by the user interface.
 */
struct aprsRxRecord
{
    char source[APRS_RX_SOURCE_LEN]; ///< Source callsign, optionally with SSID.
    char info[APRS_RX_INFO_LEN];     ///< APRS information field.
    bool hasPosition;                ///< True if latitude and longitude are valid.
    int32_t latitude;                ///< Latitude, in millionths of a degree.
    int32_t longitude;               ///< Longitude, in millionths of a degree.
};

/**
 * Add a received packet to the store.
 *
 * The store keeps the most recent packets only; adding one when it is full
 * overwrites the oldest packet.
 *
 * @param record: packet to store.
 */
void aprsRxStorePush(const struct aprsRxRecord *record);

/**
 * Get the number of packets currently stored.
 *
 * @return number of stored packets, at most APRS_RX_STORE_SIZE.
 */
uint8_t aprsRxStoreCount(void);

/**
 * Get a stored packet, counted from the newest one.
 *
 * @param index: zero for the newest packet.
 * @param record: destination buffer.
 * @return true on success, false if the index is out of range.
 */
bool aprsRxStoreGet(const uint8_t index, struct aprsRxRecord *record);

/** Remove all the stored packets. */
void aprsRxStoreClear(void);

#ifdef __cplusplus
}
#endif

#endif /* APRS_RX_STORE_H */
