/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/Afsk1200.hpp"

namespace aprs
{

/**
 * One period of a sine wave, 256 samples, unsigned 8 bit.
 *
 * The same table used by the CTCSS generator, so that the tone being sent
 * through the FM modulator has the same amplitude scaling.
 */
static const uint8_t sineTable[256] = {
    128, 131, 134, 137, 140, 143, 146, 149, 152, 155, 158, 162, 165, 167, 170,
    173, 176, 179, 182, 185, 188, 190, 193, 196, 198, 201, 203, 206, 208, 211,
    213, 215, 218, 220, 222, 224, 226, 228, 230, 232, 234, 235, 237, 238, 240,
    241, 243, 244, 245, 246, 248, 249, 250, 250, 251, 252, 253, 253, 254, 254,
    254, 255, 255, 255, 255, 255, 255, 255, 254, 254, 254, 253, 253, 252, 251,
    250, 250, 249, 248, 246, 245, 244, 243, 241, 240, 238, 237, 235, 234, 232,
    230, 228, 226, 224, 222, 220, 218, 215, 213, 211, 208, 206, 203, 201, 198,
    196, 193, 190, 188, 185, 182, 179, 176, 173, 170, 167, 165, 162, 158, 155,
    152, 149, 146, 143, 140, 137, 134, 131, 128, 124, 121, 118, 115, 112, 109,
    106, 103, 100, 97,  93,  90,  88,  85,  82,  79,  76,  73,  70,  67,  65,
    62,  59,  57,  54,  52,  49,  47,  44,  42,  40,  37,  35,  33,  31,  29,
    27,  25,  23,  21,  20,  18,  17,  15,  14,  12,  11,  10,  9,   7,   6,
    5,   5,   4,   3,   2,   2,   1,   1,   1,   0,   0,   0,   0,   0,   0,
    0,   1,   1,   1,   2,   2,   3,   4,   5,   5,   6,   7,   9,   10,  11,
    12,  14,  15,  17,  18,  20,  21,  23,  25,  27,  29,  31,  33,  35,  37,
    40,  42,  44,  47,  49,  52,  54,  57,  59,  62,  65,  67,  70,  73,  76,
    79,  82,  85,  88,  90,  93,  97,  100, 103, 106, 109, 112, 115, 118, 121,
    124
};

Afsk1200::Afsk1200(const uint32_t sampleRate) :
    sampleRate(sampleRate), incMark(0), incSpace(0), increment(0), phase(0),
    bitAcc(0), bits(nullptr), bitLength(0), bitPosition(0), active(false)
{
    if (sampleRate != 0) {
        incMark = static_cast<uint32_t>((static_cast<uint64_t>(MARK_TONE) << 32)
                                        / sampleRate);
        incSpace = static_cast<uint32_t>(
            (static_cast<uint64_t>(SPACE_TONE) << 32) / sampleRate);
    }
}

void Afsk1200::start(const uint8_t *bits, const size_t bitLength)
{
    this->bits = bits;
    this->bitLength = bitLength;
    bitPosition = 0;
    phase = 0;
    bitAcc = 0;
    increment = incMark;

    active = (bits != nullptr) && (bitLength > 0) && (sampleRate != 0);

    if (active)
        nextBit();
}

void Afsk1200::stop()
{
    active = false;
    bits = nullptr;
}

bool Afsk1200::running() const
{
    return active;
}

void Afsk1200::nextBit()
{
    const size_t byteIndex = bitPosition >> 3;
    const uint8_t shift = 7 - (bitPosition & 0x07);
    const uint8_t bit = (bits[byteIndex] >> shift) & 0x01;

    /* NRZI: a zero bit toggles the tone, a one bit leaves it unchanged. */
    if (bit == 0)
        increment = (increment == incMark) ? incSpace : incMark;
}

uint8_t Afsk1200::sample()
{
    if (active == false)
        return MID_SAMPLE;

    bitAcc += BAUDRATE;

    if (bitAcc >= sampleRate) {
        bitAcc -= sampleRate;

        if ((bitPosition + 1) >= bitLength) {
            active = false;
        } else {
            bitPosition++;
            nextBit();
        }
    }

    phase += increment;
    return sineTable[(phase >> 24) & 0xFF];
}

} // namespace aprs
