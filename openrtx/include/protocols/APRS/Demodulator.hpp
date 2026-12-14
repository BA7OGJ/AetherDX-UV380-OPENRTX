/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_DEMODULATOR_H
#define APRS_DEMODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include "core/audio_stream.h"
#include "core/dsp.h"
#include "core/fir.hpp"
#include "protocols/APRS/FrameDecoder.hpp"
#include "protocols/APRS/Slicer.hpp"
#include "protocols/APRS/constants.h"

namespace aprs
{

/**
 * AFSK1200 demodulator for APRS.
 *
 * The demodulator expects baseband audio sampled at 9600 Hz. It removes the
 * DC component, separates the 1200 Hz mark and 2200 Hz space tones through
 * quadrature correlators and feeds the resulting baseband signal to the
 * slicer and HDLC frame decoder.
 */
class Demodulator
{
public:
    /** Constructor. */
    Demodulator();

    /** Destructor. */
    ~Demodulator();

    /** Clear the filter and decoder state. */
    void reset();

    /**
     * Process one baseband sample.
     *
     * @param input: baseband audio sample.
     * @return true if a frame with a valid check sequence is ready.
     */
    bool sample(int16_t input);

    /**
     * Process a block of baseband samples.
     *
     * @param samples: pointer to the samples.
     * @param len: number of samples.
     * @return true if at least one frame with a valid check sequence is ready.
     */
    bool update(const int16_t *samples, size_t len);

    /**
     * Process an audio data block.
     *
     * @param block: block of baseband audio.
     * @return true if at least one frame with a valid check sequence is ready.
     */
    bool update(dataBlock_t block);

    /**
     * Get the frame that was just decoded.
     *
     * @return reference to the decoded frame.
     */
    const HdlcFrame &getFrame();

    /**
     * Return the digital carrier detect state.
     *
     * @return true if a carrier is detected, false otherwise.
     */
    bool carrierDetected() const;

    /**
     * Return the digital carrier detect state.
     *
     * @return true if a carrier is detected, false otherwise.
     */
    bool getDCD() const;

private:
    /**
     * Demodulate one baseband sample.
     *
     * @param input: DC blocked and scaled audio sample.
     * @return difference between the mark and space tone magnitudes.
     */
    int16_t demod(int16_t input);

    // Derived from pymodem by Nino Carrillo and aprs_prototype by rxt1077.
    // The coefficients are Q15: the original integer taps scaled by 2048 for
    // the band-pass and correlator filters, by 4096 for the low-pass filter.
    static constexpr size_t BPF_SIZE = 7;               ///< Input filter taps.
    static constexpr std::array<int16_t, BPF_SIZE> BPF_TAPS = {
        -2048, -2048, 2048, 4096, 2048, -2048, -2048,
    };
    static constexpr size_t LPF_SIZE = 4;               ///< Output filter taps.
    static constexpr std::array<int16_t, LPF_SIZE> LPF_TAPS = {
        4096, 8192, 8192, 4096,
    };
    static constexpr size_t CORRELATOR_SIZE = 8;        ///< Correlator taps.
    static constexpr std::array<int16_t, CORRELATOR_SIZE> MARK_CORRELATOR_I = {
        16384, 10240, 0, -10240, -16384, -10240, 0, 10240,
    };
    static constexpr std::array<int16_t, CORRELATOR_SIZE> MARK_CORRELATOR_Q = {
        0, 10240, 16384, 10240, 0, -10240, -16384, -10240,
    };
    static constexpr std::array<int16_t, CORRELATOR_SIZE> SPACE_CORRELATOR_I = {
        16384, 2048, -14336, -6144, 12288, 8192, -10240, -12288,
    };
    static constexpr std::array<int16_t, CORRELATOR_SIZE> SPACE_CORRELATOR_Q = {
        0, 14336, 4096, -14336, -6144, 12288, 10240, -8192,
    };

    Fir<int16_t, BPF_SIZE, int16_t, int32_t> bpf;            ///< Input filter.
    Fir<int16_t, LPF_SIZE, int16_t, int32_t> lpf;            ///< Output filter.
    Fir<int16_t, CORRELATOR_SIZE, int16_t, int32_t> markI;   ///< Mark I.
    Fir<int16_t, CORRELATOR_SIZE, int16_t, int32_t> markQ;   ///< Mark Q.
    Fir<int16_t, CORRELATOR_SIZE, int16_t, int32_t> spaceI;  ///< Space I.
    Fir<int16_t, CORRELATOR_SIZE, int16_t, int32_t> spaceQ;  ///< Space Q.
    struct dcBlock dcBlock;                ///< DC removal filter state.
    Slicer slicer;                         ///< Clock recovery and slicer.
    FrameDecoder decoder;                  ///< HDLC frame decoder.
};

} // namespace aprs

#endif // APRS_DEMODULATOR_H
