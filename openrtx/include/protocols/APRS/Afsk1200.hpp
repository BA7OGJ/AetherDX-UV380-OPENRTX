/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AFSK1200_HPP
#define AFSK1200_HPP

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstddef>
#include <cstdint>

namespace aprs
{

/**
 * AFSK modulator for 1200 baud packet radio.
 *
 * The modulator turns an HDLC bit stream into audio samples using the Bell 202
 * tone pair, 1200 Hz for a mark and 2200 Hz for a space, with non return to
 * zero inverted encoding: a zero bit toggles the tone, a one bit leaves it
 * unchanged.
 *
 * The class is platform independent and driven by the caller, which decides
 * the sampling rate and feeds the samples to the tone generator of the target.
 */
class Afsk1200
{
public:
    static constexpr uint32_t MARK_TONE  = 1200; ///< Mark tone frequency, Hz.
    static constexpr uint32_t SPACE_TONE = 2200; ///< Space tone frequency, Hz.
    static constexpr uint32_t BAUDRATE   = 1200; ///< Symbol rate, baud.
    static constexpr uint8_t  MID_SAMPLE = 128;  ///< Sample value for silence.

    /**
     * Constructor.
     *
     * @param sampleRate: rate at which sample() is called, in samples/second.
     */
    explicit Afsk1200(const uint32_t sampleRate);

    /**
     * Start modulating a bit stream.
     *
     * @param bits: bit packed data, most significant bit first.
     * @param bitLength: number of bits to transmit.
     */
    void start(const uint8_t *bits, const size_t bitLength);

    /** Stop the transmission, sample() returns silence afterwards. */
    void stop();

    /**
     * Tell whether the transmission is still in progress.
     *
     * @return true while there are bits left to transmit.
     */
    bool running() const;

    /**
     * Produce the next audio sample.
     *
     * @return sample value in range 0 - 255, MID_SAMPLE when idle.
     */
    uint8_t sample();

private:
    /** Apply the bit at the current position to the NRZI encoder. */
    void nextBit();

    uint32_t sampleRate;   ///< Sampling rate, in samples/second.
    uint32_t incMark;      ///< Phase increment for the mark tone.
    uint32_t incSpace;     ///< Phase increment for the space tone.
    uint32_t increment;    ///< Phase increment currently in use.
    uint32_t phase;        ///< 32 bit phase accumulator.
    uint64_t bitAcc;       ///< Bit clock accumulator.
    const uint8_t *bits;   ///< Bit stream being transmitted.
    size_t bitLength;      ///< Length of the bit stream, in bits.
    size_t bitPosition;    ///< Index of the bit currently applied.
    bool   active;         ///< Transmission in progress.
};

} // namespace aprs

#endif // AFSK1200_HPP
