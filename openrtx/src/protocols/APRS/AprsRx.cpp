/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/AprsRx.hpp"
#include <cstring>

namespace aprs
{

/** HDLC control field of an unnumbered information frame. */
static constexpr uint8_t CONTROL_UI = 0x03;

/** AX.25 protocol identifier used by APRS. */
static constexpr uint8_t PID_APRS = 0xF0;

/** Length of the APRS timestamp following the data type identifier. */
static constexpr size_t TIMESTAMP_LEN = 7;

/** Length of an uncompressed position without timestamp. */
static constexpr size_t POSITION_LEN = 19;

/** Size of the callsign field inside an encoded AX.25 address. */
static constexpr size_t ADDRESS_CALL_SIZE = 6;

/**
 * Tell whether a character is a decimal digit.
 *
 * @param c: character to check.
 * @return true if c is a digit.
 */
static bool isDigit(const char c)
{
    return (c >= '0') && (c <= '9');
}

/**
 * Parse a fixed number of decimal digits.
 *
 * @param text: first character of the digit sequence.
 * @param len: number of digits.
 * @param value: destination for the parsed value.
 * @return true on success, false if a non-digit is found.
 */
static bool parseDigits(const char *text, const size_t len, uint32_t &value)
{
    uint32_t result = 0;

    for (size_t i = 0; i < len; i++) {
        if (isDigit(text[i]) == false)
            return false;

        result = (result * 10) + static_cast<uint32_t>(text[i] - '0');
    }

    value = result;
    return true;
}

/**
 * Decode one AX.25 address field.
 *
 * @param in: encoded address, seven bytes.
 * @param call: destination for the NUL terminated callsign, at least 7 bytes.
 * @param ssid: destination for the SSID.
 * @return true on success, false if the address is malformed.
 */
static bool parseAddress(const uint8_t *in, char *call, uint8_t &ssid)
{
    size_t len = 0;

    for (size_t i = 0; i < ADDRESS_CALL_SIZE; i++) {
        const char c = static_cast<char>((in[i] >> 1) & 0x7F);

        if (c == ' ')
            break;

        if ((c < 33) || (c > 126))
            return false;

        call[len++] = c;
    }

    call[len] = '\0';

    if (len == 0)
        return false;

    ssid = (in[6] >> 1) & 0x0F;
    return true;
}

/**
 * Convert an APRS coordinate in degrees and hundredths of a minute to
 * millionths of a degree.
 *
 * @param degrees: degrees part.
 * @param min100: hundredths of a minute, in range 0 - 5999.
 * @return the absolute coordinate in millionths of a degree.
 */
static int32_t coordinateToMicro(const uint32_t degrees, const uint32_t min100)
{
    const uint32_t minuteMicro = (min100 * 10000U + 30U) / 60U;
    return static_cast<int32_t>((degrees * 1000000U) + minuteMicro);
}

/**
 * Parse the latitude or longitude part of an uncompressed position report.
 *
 * @param text: first character of the coordinate.
 * @param digits: number of degree digits, 2 for latitude, 3 for longitude.
 * @param maxDegrees: largest allowed absolute value of degrees.
 * @param positive: character for the positive hemisphere.
 * @param negative: character for the negative hemisphere.
 * @param coord: destination for the coordinate in millionths of a degree.
 * @return true on success, false if the coordinate is malformed or out of
 * range.
 */
static bool parseCoordinate(const char *text, const size_t digits,
                            const uint32_t maxDegrees, const char positive,
                            const char negative, int32_t &coord)
{
    uint32_t degrees = 0;
    uint32_t minutes = 0;
    uint32_t fraction = 0;

    if ((parseDigits(text, digits, degrees) == false)
        || (parseDigits(text + digits, 2, minutes) == false)
        || (text[digits + 2] != '.')
        || (parseDigits(text + digits + 3, 2, fraction) == false))
        return false;

    const char hemisphere = text[digits + 5];

    if ((hemisphere != positive) && (hemisphere != negative))
        return false;

    const uint32_t min100 = (minutes * 100U) + fraction;

    if ((minutes >= 60U) || (degrees > maxDegrees)
        || ((degrees == maxDegrees) && (min100 != 0U)))
        return false;

    coord = coordinateToMicro(degrees, min100);

    if (hemisphere == negative)
        coord = -coord;

    return true;
}

/**
 * Parse an uncompressed APRS position report.
 *
 * @param info: information field.
 * @param len: length of the information field.
 * @param positionOffset: offset of the latitude within info.
 * @param hasTimestamp: set to true for a timestamped position report.
 * @param out: packet receiving the parsed coordinates.
 * @return true on success, false if the position is malformed.
 */
static bool parsePosition(const char *info, const size_t len,
                          const size_t positionOffset, bool &hasTimestamp,
                          AprsPacket &out)
{
    if ((len < positionOffset) || ((len - positionOffset) < POSITION_LEN))
        return false;

    const char *text = info + positionOffset;
    int32_t latitude = 0;
    int32_t longitude = 0;

    if (parseCoordinate(text, 2, 90, 'N', 'S', latitude) == false)
        return false;

    /* Skip the latitude hemisphere, symbol table and longitude. */
    const char *lonText = text + 9;

    if (parseCoordinate(lonText, 3, 180, 'E', 'W', longitude) == false)
        return false;

    out.latitude = latitude;
    out.longitude = longitude;
    out.hasTimestamp = hasTimestamp;
    return true;
}

/**
 * Classify and parse the APRS information field.
 *
 * @param out: packet whose information field is ready.
 */
static void parseInfo(AprsPacket &out)
{
    const size_t len = out.infoLen;

    out.position = false;
    out.status = false;
    out.hasTimestamp = false;

    if (len == 0)
        return;

    const char type = out.info[0];

    if (type == '>') {
        out.status = true;
        return;
    }

    if ((type != '!') && (type != '=') && (type != '@') && (type != '/'))
        return;

    size_t positionOffset = 1;
    bool hasTimestamp = false;

    if ((type == '@') || (type == '/')) {
        if (len < (1 + TIMESTAMP_LEN))
            return;

        uint32_t timestamp = 0;

        if (parseDigits(&out.info[1], 6, timestamp) == false)
            return;

        const char indicator = out.info[7];

        if ((indicator != 'z') && (indicator != 'Z') && (indicator != '/')
            && (indicator != 'h') && (indicator != 'H'))
            return;

        positionOffset = 1 + TIMESTAMP_LEN;
        hasTimestamp = true;
    }

    out.position = parsePosition(out.info, len, positionOffset, hasTimestamp,
                                 out);
}

/**
 * Parse a decoded AX.25 frame into an APRS packet.
 *
 * @param data: frame bytes, frame check sequence included.
 * @param len: frame length in bytes.
 * @param out: destination packet.
 * @return true on success, false if the frame is malformed.
 */
static bool parseFrame(const uint8_t *data, const size_t len, AprsPacket &out)
{
    memset(&out, 0, sizeof(out));

    if (len < 2)
        return false;

    const size_t payloadLen = len - 2;
    size_t offset = 0;
    size_t addressCount = 0;
    bool lastAddress = false;

    while ((lastAddress == false)
           && ((offset + APRS_ADDRESS_SIZE) <= payloadLen)
           && (addressCount < APRS_MAX_ADDRESSES)) {
        lastAddress = (data[offset + (APRS_ADDRESS_SIZE - 1)] & 0x01) != 0;
        offset += APRS_ADDRESS_SIZE;
        addressCount++;
    }

    if ((lastAddress == false) || (addressCount < 2)
        || ((offset + 2) > payloadLen))
        return false;

    if ((data[offset] != CONTROL_UI) || (data[offset + 1] != PID_APRS))
        return false;

    if (parseAddress(data, out.destination, out.destinationSsid) == false)
        return false;

    if (parseAddress(&data[APRS_ADDRESS_SIZE], out.source, out.sourceSsid)
        == false)
        return false;

    offset += 2;

    const size_t infoLen = payloadLen - offset;

    if (infoLen > APRS_MAX_INFO)
        return false;

    memcpy(out.info, &data[offset], infoLen);
    out.info[infoLen] = '\0';
    out.infoLen = static_cast<uint16_t>(infoLen);

    parseInfo(out);
    return true;
}

AprsRx::AprsRx() :
    demodulator(), pending(), frameCallback(nullptr), hasPending(false)
{
    reset();
}

AprsRx::~AprsRx()
{
}

void AprsRx::setFrameCallback(const FrameCallback callback)
{
    frameCallback = callback;
}

void AprsRx::reset()
{
    demodulator.reset();
    memset(&pending, 0, sizeof(pending));
    hasPending = false;
}

bool AprsRx::update(const int16_t *samples, const size_t len)
{
    bool decoded = false;

    if (samples == nullptr)
        return false;

    for (size_t i = 0; i < len; i++) {
        if (demodulator.sample(samples[i]) == false)
            continue;

        const HdlcFrame &frame = demodulator.getFrame();

        if ((frameCallback != nullptr) && (frame.len >= 2U))
            frameCallback(frame.data.data(), frame.len - 2U);

        AprsPacket packet;

        if (parseFrame(frame.data.data(), frame.len, packet) == false)
            continue;

        pending = packet;
        hasPending = true;
        decoded = true;
    }

    return decoded;
}

bool AprsRx::update(const dataBlock_t block)
{
    return update(block.data, block.len);
}

bool AprsRx::getPacket(AprsPacket &out)
{
    if (hasPending == false)
        return false;

    out = pending;
    hasPending = false;
    return true;
}

bool AprsRx::carrierDetected() const
{
    return demodulator.carrierDetected();
}

} // namespace aprs
