/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>

#include "protocols/APRS/Afsk1200.hpp"
#include "protocols/APRS/AprsBeacon.hpp"
#include "protocols/APRS/Ax25Frame.hpp"

namespace
{

constexpr size_t BIT_BUFFER_SIZE = 1024;

/**
 * Read one bit from a bit packed buffer, most significant bit first.
 */
uint8_t getBit(const uint8_t *bits, const size_t position)
{
    return (bits[position >> 3] >> (7 - (position & 0x07))) & 0x01;
}

/**
 * Decode an HDLC stream made of one opening flag, the stuffed frame and one
 * closing flag.
 *
 * @param bits: bit packed stream.
 * @param totalBits: length of the stream in bits.
 * @param out: decoded frame bytes.
 * @param maxBytes: capacity of the destination buffer.
 * @return number of decoded bytes, zero on error.
 */
size_t hdlcDecode(const uint8_t *bits, const size_t totalBits, uint8_t *out,
                  const size_t maxBytes)
{
    size_t position = 8; /* Skip the opening flag. */
    size_t ones = 0;
    size_t outLen = 0;
    size_t bitCount = 0;
    uint8_t current = 0;

    while (position < totalBits) {
        const uint8_t bit = getBit(bits, position++);

        if (ones == 5) {
            if (bit == 0) {
                /* Stuffed bit, discard it and keep decoding. */
                ones = 0;
                continue;
            }

            /* Six ones in a row: closing flag. */
            return outLen;
        }

        if (bit != 0)
            ones++;
        else
            ones = 0;

        current |= static_cast<uint8_t>(bit << bitCount);

        if (++bitCount == 8) {
            if (outLen >= maxBytes)
                return 0;

            out[outLen++] = current;
            current = 0;
            bitCount = 0;
        }
    }

    return 0;
}

/**
 * Count zero crossings of a sample sequence, used to estimate its frequency.
 */
size_t countZeroCrossings(const uint8_t *samples, const size_t length)
{
    size_t crossings = 0;
    bool above = samples[0] >= aprs::Afsk1200::MID_SAMPLE;

    for (size_t i = 1; i < length; i++) {
        const bool nowAbove = samples[i] >= aprs::Afsk1200::MID_SAMPLE;

        if (nowAbove != above)
            crossings++;

        above = nowAbove;
    }

    return crossings;
}

/**
 * Encode a position beacon frame, decode it again and check the destination,
 * source, digipeater, control, PID and information fields.
 *
 * @param frame: frame built by buildPositionBeacon().
 * @param info: expected information field, data type included.
 */
void requireBeaconFrame(aprs::Ax25Frame &frame, const char *info)
{
    uint8_t bits[BIT_BUFFER_SIZE] = { 0 };

    const size_t length = frame.encode(bits, sizeof(bits));
    REQUIRE(length > 0);

    uint8_t decoded[512] = { 0 };
    const size_t decodedLen = hdlcDecode(bits, length * 8, decoded,
                                         sizeof(decoded));
    const size_t infoLen = strlen(info);

    /* destination APRS, SSID 0 */
    REQUIRE(decodedLen > 25);
    REQUIRE(decoded[0] == static_cast<uint8_t>('A' << 1));
    REQUIRE(decoded[1] == static_cast<uint8_t>('P' << 1));
    REQUIRE(decoded[2] == static_cast<uint8_t>('R' << 1));
    REQUIRE(decoded[3] == static_cast<uint8_t>('S' << 1));
    REQUIRE(decoded[4] == static_cast<uint8_t>(' ' << 1));
    REQUIRE(decoded[5] == static_cast<uint8_t>(' ' << 1));
    REQUIRE(decoded[6] == 0x60);

    /* source BA7OGJ, SSID 9 */
    REQUIRE(decoded[7] == static_cast<uint8_t>('B' << 1));
    REQUIRE(decoded[8] == static_cast<uint8_t>('A' << 1));
    REQUIRE(decoded[9] == static_cast<uint8_t>('7' << 1));
    REQUIRE(decoded[10] == static_cast<uint8_t>('O' << 1));
    REQUIRE(decoded[11] == static_cast<uint8_t>('G' << 1));
    REQUIRE(decoded[12] == static_cast<uint8_t>('J' << 1));
    REQUIRE(decoded[13] == 0x72);

    /* digipeater WIDE1-1 */
    REQUIRE(decoded[14] == static_cast<uint8_t>('W' << 1));
    REQUIRE(decoded[15] == static_cast<uint8_t>('I' << 1));
    REQUIRE(decoded[16] == static_cast<uint8_t>('D' << 1));
    REQUIRE(decoded[17] == static_cast<uint8_t>('E' << 1));
    REQUIRE(decoded[18] == static_cast<uint8_t>('1' << 1));
    REQUIRE(decoded[19] == static_cast<uint8_t>(' ' << 1));
    REQUIRE(decoded[20] == 0x63);

    /* control, PID and information field */
    REQUIRE(decoded[21] == 0x03);
    REQUIRE(decoded[22] == 0xF0);
    REQUIRE(decodedLen == (23 + infoLen + 2));
    REQUIRE(memcmp(&decoded[23], info, infoLen) == 0);

    /* frame check sequence over everything which precedes it */
    const uint16_t fcs = aprs::ax25Fcs(decoded, decodedLen - 2);
    REQUIRE(decoded[decodedLen - 2] == static_cast<uint8_t>(fcs & 0xFF));
    REQUIRE(decoded[decodedLen - 1] == static_cast<uint8_t>(fcs >> 8));
}

} // namespace

TEST_CASE("APRS status beacon carries callsign, SSID and text", "[aprs]")
{
    aprs::Ax25Frame frame;
    uint8_t bits[BIT_BUFFER_SIZE] = { 0 };

    REQUIRE(aprs::buildStatusBeacon(frame, "BA7OGJ", 9, "hello"));

    const size_t length = frame.encode(bits, sizeof(bits));
    REQUIRE(length > 0);

    uint8_t decoded[512] = { 0 };
    const size_t decodedLen = hdlcDecode(bits, length * 8, decoded,
                                         sizeof(decoded));

    /* source callsign BA7OGJ with SSID 9, extension bit on the last address */
    REQUIRE(decodedLen > 16);
    REQUIRE(decoded[7] == static_cast<uint8_t>('B' << 1));
    REQUIRE(decoded[8] == static_cast<uint8_t>('A' << 1));
    REQUIRE(decoded[9] == static_cast<uint8_t>('7' << 1));
    REQUIRE(decoded[10] == static_cast<uint8_t>('O' << 1));
    REQUIRE(decoded[11] == static_cast<uint8_t>('G' << 1));
    REQUIRE(decoded[12] == static_cast<uint8_t>('J' << 1));
    REQUIRE(decoded[13] == 0x72); /* 0x60 | (9 << 1) */

    /* digipeater WIDE1-1, which carries the extension bit */
    REQUIRE(decoded[14] == static_cast<uint8_t>('W' << 1));
    REQUIRE(decoded[15] == static_cast<uint8_t>('I' << 1));
    REQUIRE(decoded[16] == static_cast<uint8_t>('D' << 1));
    REQUIRE(decoded[17] == static_cast<uint8_t>('E' << 1));
    REQUIRE(decoded[18] == static_cast<uint8_t>('1' << 1));
    REQUIRE(decoded[19] == static_cast<uint8_t>(' ' << 1));
    REQUIRE(decoded[20] == 0x63); /* 0x60 | (1 << 1) | extension */

    /* control, PID and status text */
    REQUIRE(decoded[21] == 0x03);
    REQUIRE(decoded[22] == 0xF0);
    REQUIRE(decoded[23] == static_cast<uint8_t>('>'));
    REQUIRE(memcmp(&decoded[24], "hello", 5) == 0);
    REQUIRE(decodedLen == (24 + 5 + 2));

    /* and the frame check sequence must be valid */
    const uint16_t fcs = aprs::ax25Fcs(decoded, decodedLen - 2);
    REQUIRE(decoded[decodedLen - 2] == static_cast<uint8_t>(fcs & 0xFF));
    REQUIRE(decoded[decodedLen - 1] == static_cast<uint8_t>(fcs >> 8));
}

TEST_CASE("APRS status beacon rejects oversized text", "[aprs]")
{
    aprs::Ax25Frame frame;

    /* 61 characters, one more than the maximum allowed. */
    char text[64];
    memset(text, 'A', 61);
    text[61] = '\0';

    REQUIRE(aprs::buildStatusBeacon(frame, "BA7OGJ", 9, text) == false);
    REQUIRE(aprs::buildStatusBeacon(frame, "BA7OGJ", 9, "ok"));
}

TEST_CASE("APRS position beacon encodes coordinates and comment", "[aprs]")
{
    aprs::Ax25Frame frame;

    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, 39912345, 116397128,
                                      "hello"));
    requireBeaconFrame(frame, "!3954.74N/11623.83E>hello");
}

TEST_CASE("APRS position beacon encodes southern and western coordinates",
          "[aprs]")
{
    aprs::Ax25Frame frame;

    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, -33512345, -7025128,
                                      "south"));
    requireBeaconFrame(frame, "!3330.74S/00701.51W>south");
}

TEST_CASE("APRS position beacon rounds coordinates up to the next degree",
          "[aprs]")
{
    aprs::Ax25Frame frame;

    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, 39999999, 116999999,
                                      "carry"));
    requireBeaconFrame(frame, "!4000.00N/11700.00E>carry");
}

TEST_CASE("APRS position beacon rejects oversized comment", "[aprs]")
{
    aprs::Ax25Frame frame;
    char comment[64];

    /* 61 characters, one more than the maximum allowed. */
    memset(comment, 'A', 61);
    comment[61] = '\0';
    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, 39912345, 116397128,
                                      comment)
            == false);

    /* 60 characters are accepted. */
    comment[60] = '\0';
    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, 39912345, 116397128,
                                      comment));
}

TEST_CASE("APRS position beacon rejects empty and invalid callsigns", "[aprs]")
{
    aprs::Ax25Frame frame;

    REQUIRE(aprs::buildPositionBeacon(frame, nullptr, 9, 0, 0, "x") == false);
    REQUIRE(aprs::buildPositionBeacon(frame, "", 9, 0, 0, "x") == false);
    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJX", 9, 0, 0, "x") == false);

    /* SSID out of range is rejected by the AX.25 address encoder. */
    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 16, 0, 0, "x") == false);

    /* A valid call still succeeds after the rejected attempts. */
    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, 0, 0, "x"));
    requireBeaconFrame(frame, "!0000.00N/00000.00E>x");
}

TEST_CASE("APRS position beacon rejects out-of-range coordinates", "[aprs]")
{
    aprs::Ax25Frame frame;

    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, 90000001, 0, "x")
            == false);
    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, -90000001, 0, "x")
            == false);
    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, 0, 180000001, "x")
            == false);
    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, 0, -180000001, "x")
            == false);

    /* The coordinate limits themselves are valid. */
    REQUIRE(aprs::buildPositionBeacon(frame, "BA7OGJ", 9, 90000000, -180000000,
                                      "edge"));
}

TEST_CASE("AX.25 frame check sequence matches the CRC-16/X.25 check value",
          "[aprs][ax25]")
{
    const uint8_t data[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
    REQUIRE(aprs::ax25Fcs(data, sizeof(data)) == 0x906E);
}

TEST_CASE("AX.25 UI frame is laid out as expected", "[aprs][ax25]")
{
    aprs::Ax25Frame frame;
    uint8_t bits[BIT_BUFFER_SIZE] = { 0 };

    REQUIRE(frame.setDestination("APRS", 0));
    REQUIRE(frame.setSource("N0CALL", 0));
    REQUIRE(frame.setInfo(">hello"));

    const size_t length = frame.encode(bits, sizeof(bits));
    REQUIRE(length > 0);

    uint8_t decoded[512] = { 0 };
    const size_t decodedLen = hdlcDecode(bits, length * 8, decoded,
                                         sizeof(decoded));

    /* destination "APRS", SSID 0, extension bit only on the last address */
    REQUIRE(decodedLen > 14);
    REQUIRE(decoded[0] == static_cast<uint8_t>('A' << 1));
    REQUIRE(decoded[1] == static_cast<uint8_t>('P' << 1));
    REQUIRE(decoded[2] == static_cast<uint8_t>('R' << 1));
    REQUIRE(decoded[3] == static_cast<uint8_t>('S' << 1));
    REQUIRE(decoded[4] == static_cast<uint8_t>(' ' << 1));
    REQUIRE(decoded[5] == static_cast<uint8_t>(' ' << 1));
    REQUIRE(decoded[6] == 0x60);

    /* source "N0CALL", SSID 0, extension bit on the last byte */
    REQUIRE(decoded[7] == static_cast<uint8_t>('N' << 1));
    REQUIRE(decoded[8] == static_cast<uint8_t>('0' << 1));
    REQUIRE(decoded[9] == static_cast<uint8_t>('C' << 1));
    REQUIRE(decoded[10] == static_cast<uint8_t>('A' << 1));
    REQUIRE(decoded[11] == static_cast<uint8_t>('L' << 1));
    REQUIRE(decoded[12] == static_cast<uint8_t>('L' << 1));
    REQUIRE(decoded[13] == 0x61);

    /* control and PID fields */
    REQUIRE(decoded[14] == 0x03);
    REQUIRE(decoded[15] == 0xF0);

    /* information field */
    REQUIRE(decodedLen == (16 + 6 + 2));
    REQUIRE(memcmp(&decoded[16], ">hello", 6) == 0);

    /* frame check sequence over everything which precedes it */
    const uint16_t fcs = aprs::ax25Fcs(decoded, decodedLen - 2);
    REQUIRE(decoded[decodedLen - 2] == static_cast<uint8_t>(fcs & 0xFF));
    REQUIRE(decoded[decodedLen - 1] == static_cast<uint8_t>(fcs >> 8));
}

TEST_CASE("AX.25 bit stuffing prevents long runs of ones", "[aprs][ax25]")
{
    aprs::Ax25Frame frame;
    uint8_t bits[BIT_BUFFER_SIZE] = { 0 };

    REQUIRE(frame.setDestination("APRS", 0));
    REQUIRE(frame.setSource("N0CALL", 0));

    /* Payload chosen to force stuffing: five or more consecutive one bits. */
    const uint8_t payload[] = { 0xFF, 0x7E, 0xFF, 0xFF, 0xFE };
    REQUIRE(frame.setInfo(payload, sizeof(payload)));

    const size_t length = frame.encode(bits, sizeof(bits));
    REQUIRE(length > 0);

    /* Between the flags no more than five consecutive ones may appear. */
    size_t ones = 0;

    for (size_t i = 8; i < ((length * 8) - 8); i++) {
        if (getBit(bits, i) != 0) {
            ones++;
            REQUIRE(ones <= 5);
        } else {
            ones = 0;
        }
    }

    /* And the payload must survive a decode round trip. */
    uint8_t decoded[512] = { 0 };
    const size_t decodedLen = hdlcDecode(bits, length * 8, decoded,
                                         sizeof(decoded));

    REQUIRE(decodedLen == (16 + sizeof(payload) + 2));
    REQUIRE(memcmp(&decoded[16], payload, sizeof(payload)) == 0);
}

TEST_CASE("AX.25 encoding needs destination and source", "[aprs][ax25]")
{
    aprs::Ax25Frame frame;
    uint8_t bits[16] = { 0 };

    /* Nothing set yet. */
    REQUIRE(frame.encode(bits, sizeof(bits)) == 0);

    /* Destination only. */
    REQUIRE(frame.setDestination("APRS", 0));
    REQUIRE(frame.encode(bits, sizeof(bits)) == 0);

    /* Too narrow output buffer must fail instead of truncating. */
    REQUIRE(frame.setSource("N0CALL", 0));
    REQUIRE(frame.encode(bits, sizeof(bits)) == 0);
}

TEST_CASE("APRS raw AX.25 encoder matches the UI frame encoder", "[aprs]")
{
    aprs::Ax25Frame frame;

    REQUIRE(frame.setDestination("APRS", 0));
    REQUIRE(frame.setSource("BA7OGJ", 9));
    REQUIRE(frame.addDigipeater("WIDE1", 1));
    REQUIRE(frame.setInfo(">hello"));

    uint8_t expected[BIT_BUFFER_SIZE] = { 0 };
    const size_t expectedLength = frame.encode(expected, sizeof(expected), 4);
    REQUIRE(expectedLength > 0);

    const uint8_t raw[] = { 'A' << 1, 'P' << 1, 'R' << 1, 'S' << 1, ' ' << 1,
                            ' ' << 1, 0x60,     'B' << 1, 'A' << 1, '7' << 1,
                            'O' << 1, 'G' << 1, 'J' << 1, 0x72,     'W' << 1,
                            'I' << 1, 'D' << 1, 'E' << 1, '1' << 1, ' ' << 1,
                            0x63,     0x03,     0xF0,     '>',      'h',
                            'e',      'l',      'l',      'o' };

    uint8_t actual[BIT_BUFFER_SIZE] = { 0 };
    const size_t actualLength = aprs::ax25EncodeFrame(raw, sizeof(raw), actual,
                                                      sizeof(actual), 4);

    REQUIRE(actualLength == expectedLength);
    REQUIRE(memcmp(actual, expected, actualLength) == 0);
    REQUIRE(aprs::ax25EncodeFrame(raw, 0, actual, sizeof(actual)) == 0);
    REQUIRE(aprs::ax25EncodeFrame(nullptr, sizeof(raw), actual, sizeof(actual))
            == 0);
    REQUIRE(aprs::ax25EncodeFrame(raw, sizeof(raw), actual, 4) == 0);
}

TEST_CASE("AFSK1200 transmits one second of mark tone", "[aprs][afsk]")
{
    constexpr uint32_t sampleRate = 8960;

    /* 1200 one bits: no tone transition, so a continuous 1200 Hz mark. */
    uint8_t bits[256];
    memset(bits, 0xFF, sizeof(bits));

    aprs::Afsk1200 modulator(sampleRate);
    modulator.start(bits, 1200);

    uint8_t samples[20480];
    size_t count = 0;

    while (modulator.running() && (count < sizeof(samples)))
        samples[count++] = modulator.sample();

    /* One second of audio at the given rate, within a couple of samples. */
    REQUIRE(count >= (sampleRate - 2));
    REQUIRE(count <= (sampleRate + 2));

    /* 1200 Hz for one second gives 2400 zero crossings. */
    const size_t crossings = countZeroCrossings(samples, count);
    REQUIRE(crossings >= 2280);
    REQUIRE(crossings <= 2520);
}

TEST_CASE("AFSK1200 encodes zero bits as tone transitions", "[aprs][afsk]")
{
    constexpr uint32_t sampleRate = 8960;

    /* 1000 zero bits: NRZI toggles the tone at every bit boundary, so the
     * average frequency is higher than a constant mark would give. */
    uint8_t bits[128];
    memset(bits, 0x00, sizeof(bits));

    aprs::Afsk1200 modulator(sampleRate);
    modulator.start(bits, 1000);

    uint8_t samples[20480];
    size_t count = 0;

    while (modulator.running() && (count < sizeof(samples)))
        samples[count++] = modulator.sample();

    REQUIRE(count > 0);

    const size_t crossings = countZeroCrossings(samples, count);

    /* A constant 1200 Hz tone would give about 2000 crossings over 0.833 s,
     * alternating tones push it above that. */
    REQUIRE(crossings > 2300);
}

TEST_CASE("AFSK1200 stays silent when idle", "[aprs][afsk]")
{
    aprs::Afsk1200 modulator(8960);
    REQUIRE(modulator.running() == false);

    for (size_t i = 0; i < 16; i++)
        REQUIRE(modulator.sample() == aprs::Afsk1200::MID_SAMPLE);
}
