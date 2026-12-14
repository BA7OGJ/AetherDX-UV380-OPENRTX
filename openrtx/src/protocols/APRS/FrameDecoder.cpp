/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/FrameDecoder.hpp"
#include "protocols/APRS/Ax25Frame.hpp"

namespace aprs
{

FrameDecoder::FrameDecoder() :
    onesCount(0),
    prevBit(0),
    workingByte(0),
    bitPos(0),
    demodFrame(),
    readyFrame(),
    frameReady(false),
    state(State::WAITING)
{
    reset();
}

FrameDecoder::~FrameDecoder()
{
}

void FrameDecoder::reset()
{
    onesCount   = 0;
    prevBit     = 0;
    workingByte = 0;
    bitPos      = 0;
    demodFrame.len = 0;
    readyFrame.len = 0;
    frameReady  = false;
    state       = State::WAITING;
}

bool FrameDecoder::decode(const uint8_t bit)
{
    const uint8_t decoded = nrziDecode(bit);
    const Signal signal   = countBits(decoded);

    switch (state)
    {
        case State::WAITING:
            if (signal == Signal::FLAG)
                state = State::INFRAME;
            break;

        case State::INFRAME:
            switch (signal)
            {
                case Signal::FLAG:
                    closeFrame();
                    break;

                case Signal::ERROR:
                    dumpFrame();
                    break;

                case Signal::NONE:
                    addToFrame(decoded);
                    break;

                case Signal::IGNORE:
                    break;
            }
            break;
    }

    return frameReady;
}

const HdlcFrame &FrameDecoder::getFrame()
{
    frameReady = false;
    return readyFrame;
}

bool FrameDecoder::available() const
{
    return frameReady;
}

uint8_t FrameDecoder::nrziDecode(const uint8_t bit)
{
    const uint8_t decoded = (bit == prevBit) ? 1 : 0;
    prevBit = bit;
    return decoded;
}

FrameDecoder::Signal FrameDecoder::countBits(const uint8_t bit)
{
    if ((onesCount == 5) && (bit == 0))
    {
        /* Stuffed zero, discard it. */
        onesCount = 0;
        return Signal::IGNORE;
    }

    if ((onesCount == 6) && (bit == 0))
    {
        /* Six ones followed by a zero is an HDLC flag. */
        onesCount = 0;
        return Signal::FLAG;
    }

    if ((onesCount == 6) && (bit == 1))
    {
        /* Seven ones in a row: framing error. */
        onesCount = 0;
        return Signal::ERROR;
    }

    if (bit != 0)
        onesCount++;
    else
        onesCount = 0;

    return Signal::NONE;
}

void FrameDecoder::closeFrame()
{
    if (demodFrame.len >= 2)
    {
        const size_t last = demodFrame.len - 2;
        const uint16_t frameFcs =
            static_cast<uint16_t>(demodFrame.data[last])
            | (static_cast<uint16_t>(demodFrame.data[last + 1]) << 8);
        const uint16_t calcFcs = ax25Fcs(demodFrame.data.data(), last);

        if (frameFcs == calcFcs)
        {
            readyFrame = demodFrame;
            readyFrame.len = demodFrame.len;
            frameReady = true;
        }
    }

    bitPos        = 0;
    workingByte   = 0;
    demodFrame.len = 0;
}

void FrameDecoder::addToFrame(const uint8_t bit)
{
    if (demodFrame.len >= APRS_PACLEN)
        return;

    if (bit != 0)
        workingByte |= static_cast<uint8_t>(1U << bitPos);

    bitPos++;

    if (bitPos >= 8)
    {
        demodFrame.data[demodFrame.len] = workingByte;
        demodFrame.len++;
        bitPos      = 0;
        workingByte = 0;
    }
}

void FrameDecoder::dumpFrame()
{
    state = State::WAITING;
    demodFrame.len = 0;
    bitPos      = 0;
    workingByte = 0;
}

} // namespace aprs
