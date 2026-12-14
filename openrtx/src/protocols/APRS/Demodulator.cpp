/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/Demodulator.hpp"
#include <cstdlib>
#include <limits>

namespace aprs
{

constexpr std::array<int16_t, Demodulator::BPF_SIZE> Demodulator::BPF_TAPS;
constexpr std::array<int16_t, Demodulator::LPF_SIZE> Demodulator::LPF_TAPS;
constexpr std::array<int16_t, Demodulator::CORRELATOR_SIZE>
    Demodulator::MARK_CORRELATOR_I;
constexpr std::array<int16_t, Demodulator::CORRELATOR_SIZE>
    Demodulator::MARK_CORRELATOR_Q;
constexpr std::array<int16_t, Demodulator::CORRELATOR_SIZE>
    Demodulator::SPACE_CORRELATOR_I;
constexpr std::array<int16_t, Demodulator::CORRELATOR_SIZE>
    Demodulator::SPACE_CORRELATOR_Q;

Demodulator::Demodulator() :
    bpf(BPF_TAPS),
    lpf(LPF_TAPS),
    markI(MARK_CORRELATOR_I),
    markQ(MARK_CORRELATOR_Q),
    spaceI(SPACE_CORRELATOR_I),
    spaceQ(SPACE_CORRELATOR_Q),
    dcBlock(),
    slicer(),
    decoder()
{
    reset();
}

Demodulator::~Demodulator()
{
}

void Demodulator::reset()
{
    bpf.reset();
    lpf.reset();
    markI.reset();
    markQ.reset();
    spaceI.reset();
    spaceQ.reset();
    dsp_resetState(dcBlock);
    slicer.reset();
    decoder.reset();
}

bool Demodulator::sample(const int16_t input)
{
    /* Remove the DC component before the mark and space correlators. */
    int16_t filtered = dsp_dcBlockFilter(&dcBlock, input);
    filtered = demod(filtered);

    const int8_t bit = slicer.slice(filtered);

    if (bit < 0)
        return false;

    return decoder.decode(static_cast<uint8_t>(bit));
}

bool Demodulator::update(const int16_t *samples, const size_t len)
{
    bool ready = false;

    if (samples == nullptr)
        return false;

    for (size_t i = 0; i < len; i++)
    {
        if (sample(samples[i]))
            ready = true;
    }

    return ready;
}

bool Demodulator::update(const dataBlock_t block)
{
    return update(block.data, block.len);
}

const HdlcFrame &Demodulator::getFrame()
{
    return decoder.getFrame();
}

bool Demodulator::carrierDetected() const
{
    return slicer.carrierDetected();
}

bool Demodulator::getDCD() const
{
    return slicer.getDCD();
}

int16_t Demodulator::demod(const int16_t input)
{
    const int16_t filteredAudio = bpf(input);

    const int32_t mark = std::abs(static_cast<int32_t>(markI(filteredAudio)))
                       + std::abs(static_cast<int32_t>(markQ(filteredAudio)));
    const int32_t space = std::abs(static_cast<int32_t>(spaceI(filteredAudio)))
                        + std::abs(static_cast<int32_t>(spaceQ(filteredAudio)));

    /* Scale the tone difference and keep it in range for the output filter. */
    int32_t diff = (mark - space) >> 1;

    if (diff > std::numeric_limits<int16_t>::max())
        diff = std::numeric_limits<int16_t>::max();
    else if (diff < std::numeric_limits<int16_t>::min())
        diff = std::numeric_limits<int16_t>::min();

    return lpf(static_cast<int16_t>(diff));
}

} // namespace aprs
