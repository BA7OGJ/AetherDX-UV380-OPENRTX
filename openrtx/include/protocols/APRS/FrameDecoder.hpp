/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FRAME_DECODER_H
#define FRAME_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include "protocols/APRS/constants.h"

namespace aprs
{

/** One AX.25 frame, frame check sequence included. */
struct HdlcFrame
{
    std::array<uint8_t, APRS_PACLEN> data; ///< Frame bytes, FCS included.
    size_t len;                            ///< Number of valid bytes in data.
};

/**
 * HDLC deframer for AX.25 frames.
 *
 * The decoder performs NRZI decoding, flag detection, bit unstuffing and
 * frame check sequence validation on the bit stream produced by the slicer.
 * A frame is only made available when its check sequence is valid.
 */
class FrameDecoder
{
public:
    /** Constructor. */
    FrameDecoder();

    /** Destructor. */
    ~FrameDecoder();

    /** Clear the decoder state and discard any pending frame. */
    void reset();

    /**
     * Feed one bit from the slicer to the HDLC decoder.
     *
     * @param bit: bit value, 0 or 1.
     * @return true if a frame with a valid check sequence is ready.
     */
    bool decode(uint8_t bit);

    /**
     * Get the frame that was just decoded.
     *
     * Calling this method consumes the frame, so a subsequent call returns
     * false from decode() until the next complete frame arrives.
     *
     * @return reference to the decoded frame.
     */
    const HdlcFrame &getFrame();

    /**
     * Tell whether a decoded frame is available.
     *
     * @return true if a frame has been decoded and not yet consumed.
     */
    bool available() const;

private:
    /** Result of examining the current bit stream. */
    enum class Signal
    {
        FLAG,   ///< A flag sequence was received.
        ERROR,  ///< An invalid run of ones was received.
        NONE,   ///< A data bit was received.
        IGNORE, ///< The bit was a stuffed zero and must be discarded.
    };

    /** State of the HDLC receiver. */
    enum class State
    {
        WAITING, ///< Waiting for an opening flag.
        INFRAME, ///< Receiving frame data.
    };

    /**
     * Perform NRZI decoding of one bit.
     *
     * @param bit: bit from the slicer.
     * @return decoded bit.
     */
    uint8_t nrziDecode(uint8_t bit);

    /**
     * Update the run of ones and classify the bit.
     *
     * @param bit: NRZI decoded bit.
     * @return signal carried by the bit.
     */
    Signal countBits(uint8_t bit);

    /** Validate and publish the frame being received. */
    void closeFrame();

    /**
     * Append one decoded bit to the frame being received.
     *
     * @param bit: decoded data bit.
     */
    void addToFrame(uint8_t bit);

    /** Discard the frame being received and return to WAITING. */
    void dumpFrame();

    uint8_t  onesCount;    ///< Number of consecutive one bits.
    uint8_t  prevBit;      ///< Previous bit for NRZI decoding.
    uint8_t  workingByte;  ///< Byte being assembled.
    uint8_t  bitPos;       ///< Position within workingByte.
    HdlcFrame demodFrame;  ///< Frame being received.
    HdlcFrame readyFrame;  ///< Last frame with a valid check sequence.
    bool      frameReady;  ///< A decoded frame is waiting to be consumed.
    State     state;       ///< Current decoder state.
};

} // namespace aprs

#endif // FRAME_DECODER_H
