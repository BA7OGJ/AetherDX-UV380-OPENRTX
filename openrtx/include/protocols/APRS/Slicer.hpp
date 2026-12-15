/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_SLICER_H
#define APRS_SLICER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstdint>
#include "protocols/APRS/constants.h"

namespace aprs
{

/**
 * Symbol clock recovery and bit slicer for 1200 baud AFSK.
 *
 * The slicer turns the demodulator baseband output into one bit decision per
 * symbol, using zero crossings of the baseband to keep the sampling clock on
 * the centre of each symbol. It also implements a digital carrier detect
 * based on the number of crossings close to the ideal sampling instant.
 */
class Slicer
{
public:
    /** Constructor. */
    Slicer();

    /** Destructor. */
    ~Slicer();

    /** Clear the clock and carrier detect state. */
    void reset();

    /**
     * Make a bit decision from one demodulator sample.
     *
     * @param input: demodulator output sample.
     * @return the bit value, or -1 if no decision was made.
     */
    int8_t slice(int16_t input);

    /**
     * Return the digital carrier detect state.
     *
     * @return true if a carrier is detected, false otherwise.
     */
    bool getDCD() const;

    /**
     * Return the digital carrier detect state.
     *
     * @return true if a carrier is detected, false otherwise.
     */
    bool carrierDetected() const;

private:
    static constexpr uint8_t SAMPLES_PER_SYMBOL =
        (APRS_SAMPLE_RATE / APRS_SYMBOL_RATE);    ///< Samples per bit.
    static constexpr uint8_t ROLLOVER_THRESH = SAMPLES_PER_SYMBOL
                                             / 2; ///< Symbol centre threshold.
    static constexpr uint8_t DCD_THRESH = 10;     ///< Crossings for carrier.
    static constexpr uint8_t DCD_BITS = 80;       ///< DCD hold time, in bits.
    static constexpr int8_t NUDGE_THRESH = 2; ///< Clock error needing a nudge.
    static constexpr int8_t NUDGE = 1;        ///< Clock adjustment step.

    int16_t lastSample;                       ///< Previous demodulator sample.
    int8_t clock;        ///< Sample position within the current symbol.
    int8_t dcdCrossings; ///< Crossings near the symbol centre.
    int8_t dcdBitTimer;  ///< Remaining carrier detect hold time, in bits.
};

} // namespace aprs

#endif // APRS_SLICER_H
