/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include "protocols/APRS/Afsk1200.hpp"
#include "protocols/APRS/AprsRx.hpp"
#include "protocols/APRS/Ax25Frame.hpp"

static constexpr size_t BIT_BUFFER_SIZE = 1024;
static constexpr size_t AUDIO_BUFFER_SIZE = 32768;
static constexpr int16_t SIGNAL_AMPLITUDE = 32;

static const char *const BASEBAND_ASSET = APRS_ASSET_DIR "/aprs.raw";

static size_t callbackFrameCount = 0;
static size_t callbackLastLength = 0;

/**
 * Count one valid AX.25 frame reported by the receiver callback.
 *
 * @param frame: frame bytes, FCS excluded.
 * @param len: number of frame bytes.
 */
static void countFrame(const uint8_t *frame, const size_t len)
{
    (void)frame;
    callbackFrameCount++;
    callbackLastLength = len;
}

static const char *const EXPECTED_INFO[] = {
    ":N2BP-7   :Testing 1",  ":N2BP-7   :Testing 2", ":N2BP-7   :Testing 3",
    ":N2BP-7   :Testing 4",  ":N2BP-7   :Testing 5", ":N2BP-7   :Testing 6",
    ":N2BP-7   :Testing 7",  ":N2BP-7   :Testing 8", ":N2BP-7   :Testing 9",
    ":N2BP-7   :Testing 10",
};

static int16_t audioBuffer[AUDIO_BUFFER_SIZE];

/**
 * Modulate a bit stream into signed 16 bit baseband audio at 9600 Hz.
 *
 * @param bits: bit packed stream, most significant bit first.
 * @param bitLength: length of the bit stream, in bits.
 * @param out: destination for the audio samples.
 * @param maxSamples: capacity of the destination buffer.
 * @param amplitude: sample amplitude, in LSBs.
 * @return number of samples produced.
 */
static size_t modulateBits(const uint8_t *bits, const size_t bitLength,
                           int16_t *out, const size_t maxSamples,
                           const int16_t amplitude)
{
    aprs::Afsk1200 modulator(aprs::APRS_SAMPLE_RATE);
    modulator.start(bits, bitLength);

    size_t count = 0;

    while (modulator.running() && (count < maxSamples)) {
        const int value = static_cast<int>(modulator.sample()) - 128;
        out[count++] = static_cast<int16_t>(value * amplitude);
    }

    return count;
}

/**
 * Encode an AX.25 frame and modulate it into baseband audio.
 *
 * @param frame: frame to encode.
 * @param out: destination for the audio samples.
 * @param maxSamples: capacity of the destination buffer.
 * @param amplitude: sample amplitude, in LSBs.
 * @return number of samples produced.
 */
static size_t modulateFrame(aprs::Ax25Frame &frame, int16_t *out,
                            const size_t maxSamples, const int16_t amplitude)
{
    uint8_t bits[BIT_BUFFER_SIZE] = { 0 };
    const size_t length = frame.encode(bits, sizeof(bits), 32);

    REQUIRE(length > 0);

    return modulateBits(bits, length * 8, out, maxSamples, amplitude);
}

/**
 * Feed audio to a receiver in 30 ms blocks and collect a decoded packet.
 *
 * @param rx: receiver under test.
 * @param samples: baseband audio samples.
 * @param count: number of samples.
 * @param out: destination for the first decoded packet.
 * @return true if a packet was decoded.
 */
static bool receivePacket(aprs::AprsRx &rx, const int16_t *samples,
                          const size_t count, aprs::AprsPacket &out)
{
    bool found = false;

    for (size_t offset = 0; offset < count; offset += aprs::APRS_BUF_SIZE) {
        const size_t remaining = count - offset;
        const size_t chunk = (remaining < aprs::APRS_BUF_SIZE) ?
                                 remaining :
                                 aprs::APRS_BUF_SIZE;

        rx.update(&samples[offset], chunk);

        aprs::AprsPacket packet;

        while (rx.getPacket(packet)) {
            out = packet;
            found = true;
        }
    }

    return found;
}

TEST_CASE("APRS receiver decodes the recorded baseband stream", "[aprs][rx]")
{
    FILE *file = fopen(BASEBAND_ASSET, "rb");
    REQUIRE(file != nullptr);

    aprs::AprsRx rx;
    int16_t block[aprs::APRS_BUF_SIZE];
    size_t packets = 0;

    while (true) {
        const size_t got = fread(block, sizeof(block[0]), aprs::APRS_BUF_SIZE,
                                 file);

        if (got == 0)
            break;

        rx.update(block, got);

        aprs::AprsPacket packet;

        while (rx.getPacket(packet)) {
            REQUIRE(packets < 10);
            REQUIRE(strcmp(packet.source, "N2BP") == 0);
            REQUIRE(packet.sourceSsid == 7);
            REQUIRE(strcmp(packet.destination, "APRS") == 0);
            REQUIRE(packet.destinationSsid == 0);
            REQUIRE(strcmp(packet.info, EXPECTED_INFO[packets]) == 0);
            REQUIRE(packet.infoLen == strlen(EXPECTED_INFO[packets]));
            REQUIRE(packet.position == false);
            REQUIRE(packet.status == false);
            packets++;
        }
    }

    fclose(file);
    REQUIRE(packets == 10);
}

TEST_CASE("APRS receiver reports every valid frame to its callback",
          "[aprs][rx]")
{
    FILE *file = fopen(BASEBAND_ASSET, "rb");
    REQUIRE(file != nullptr);

    aprs::AprsRx rx;
    rx.setFrameCallback(countFrame);

    int16_t block[aprs::APRS_BUF_SIZE];
    callbackFrameCount = 0;
    callbackLastLength = 0;

    while (true) {
        const size_t got = fread(block, sizeof(block[0]), aprs::APRS_BUF_SIZE,
                                 file);

        if (got == 0)
            break;

        rx.update(block, got);
    }

    fclose(file);
    REQUIRE(callbackFrameCount == 10);
    REQUIRE(callbackLastLength > 16);
    REQUIRE(callbackLastLength < aprs::APRS_PACLEN);
}

TEST_CASE("APRS receiver decodes an AFSK position frame end to end",
          "[aprs][rx]")
{
    aprs::Ax25Frame frame;

    REQUIRE(frame.setDestination("APRS", 0));
    REQUIRE(frame.setSource("BA7OGJ", 9));
    REQUIRE(frame.setInfo("!3954.74N/11623.83E>hello"));

    const size_t count = modulateFrame(frame, audioBuffer, AUDIO_BUFFER_SIZE,
                                       SIGNAL_AMPLITUDE);
    REQUIRE(count > 0);

    aprs::AprsRx rx;
    aprs::AprsPacket packet;

    REQUIRE(receivePacket(rx, audioBuffer, count, packet));
    REQUIRE(strcmp(packet.source, "BA7OGJ") == 0);
    REQUIRE(packet.sourceSsid == 9);
    REQUIRE(strcmp(packet.destination, "APRS") == 0);
    REQUIRE(packet.destinationSsid == 0);
    REQUIRE(strcmp(packet.info, "!3954.74N/11623.83E>hello") == 0);
    REQUIRE(packet.infoLen == strlen("!3954.74N/11623.83E>hello"));
    REQUIRE(packet.position == true);
    REQUIRE(packet.status == false);
    REQUIRE(packet.hasTimestamp == false);
    REQUIRE(packet.latitude == 39912333);
    REQUIRE(packet.longitude == 116397167);
}

TEST_CASE("APRS receiver decodes an AFSK status frame end to end", "[aprs][rx]")
{
    aprs::Ax25Frame frame;

    REQUIRE(frame.setDestination("APRS", 0));
    REQUIRE(frame.setSource("N0CALL", 0));
    REQUIRE(frame.setInfo(">OpenRTX APRS test"));

    const size_t count = modulateFrame(frame, audioBuffer, AUDIO_BUFFER_SIZE,
                                       SIGNAL_AMPLITUDE);
    REQUIRE(count > 0);

    aprs::AprsRx rx;
    aprs::AprsPacket packet;

    REQUIRE(receivePacket(rx, audioBuffer, count, packet));
    REQUIRE(strcmp(packet.source, "N0CALL") == 0);
    REQUIRE(packet.sourceSsid == 0);
    REQUIRE(strcmp(packet.info, ">OpenRTX APRS test") == 0);
    REQUIRE(packet.position == false);
    REQUIRE(packet.status == true);
}

TEST_CASE("APRS receiver decodes a timestamped position frame", "[aprs][rx]")
{
    aprs::Ax25Frame frame;

    REQUIRE(frame.setDestination("APRS", 0));
    REQUIRE(frame.setSource("BA7OGJ", 9));
    REQUIRE(frame.setInfo("@092345z3954.74N/11623.83E>hello"));

    const size_t count = modulateFrame(frame, audioBuffer, AUDIO_BUFFER_SIZE,
                                       SIGNAL_AMPLITUDE);
    REQUIRE(count > 0);

    aprs::AprsRx rx;
    aprs::AprsPacket packet;

    REQUIRE(receivePacket(rx, audioBuffer, count, packet));
    REQUIRE(packet.position == true);
    REQUIRE(packet.hasTimestamp == true);
    REQUIRE(packet.latitude == 39912333);
    REQUIRE(packet.longitude == 116397167);
    REQUIRE(strcmp(packet.info, "@092345z3954.74N/11623.83E>hello") == 0);
}

TEST_CASE("APRS receiver rejects a frame with a corrupted check sequence",
          "[aprs][rx]")
{
    aprs::Ax25Frame frame;

    REQUIRE(frame.setDestination("APRS", 0));
    REQUIRE(frame.setSource("BA7OGJ", 9));
    REQUIRE(frame.setInfo("!3954.74N/11623.83E>hello"));

    uint8_t bits[BIT_BUFFER_SIZE] = { 0 };
    const size_t length = frame.encode(bits, sizeof(bits), 32);
    REQUIRE(length > 16);

    /* Flip one bit near the end of the frame, before the closing flag. */
    const size_t corruptBit = (length * 8) - 8 - 4;
    bits[corruptBit >> 3] ^= static_cast<uint8_t>(0x80U >> (corruptBit & 0x07));

    const size_t count = modulateBits(bits, length * 8, audioBuffer,
                                      AUDIO_BUFFER_SIZE, SIGNAL_AMPLITUDE);
    REQUIRE(count > 0);

    aprs::AprsRx rx;
    bool decoded = false;

    for (size_t offset = 0; offset < count; offset += aprs::APRS_BUF_SIZE) {
        const size_t remaining = count - offset;
        const size_t chunk = (remaining < aprs::APRS_BUF_SIZE) ?
                                 remaining :
                                 aprs::APRS_BUF_SIZE;

        if (rx.update(&audioBuffer[offset], chunk))
            decoded = true;

        aprs::AprsPacket packet;

        while (rx.getPacket(packet))
            decoded = true;
    }

    REQUIRE(decoded == false);
}
