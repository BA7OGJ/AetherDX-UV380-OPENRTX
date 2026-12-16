/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_RX_HPP
#define APRS_RX_HPP

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstddef>
#include <cstdint>
#include "core/audio_stream.h"
#include "protocols/APRS/AprsPacket.hpp"
#include "protocols/APRS/Demodulator.hpp"

namespace aprs
{

/**
 * APRS receiver.
 *
 * The receiver combines the AFSK1200 demodulator, the HDLC frame decoder and
 * the AX.25/APRS parser. Baseband samples at 9600 Hz are fed in arbitrary
 * sized blocks, for example 288 samples every 30 ms, and fully received
 * packets are retrieved one at a time with getPacket().
 *
 * All storage is fixed at construction time: the receiver does not allocate
 * memory and is safe to keep in the rtx thread.
 */
class AprsRx
{
public:
    /**
     * Observer called for every AX.25 frame with a valid frame check
     * sequence. The frame is passed without its two-byte FCS.
     */
    using FrameCallback = void (*)(const uint8_t *frame, size_t len);

    /** Constructor. */
    AprsRx();

    /** Destructor. */
    ~AprsRx();

    /** Clear the receiver and discard any pending packet. */
    void reset();

    /**
     * Feed a block of baseband audio to the receiver.
     *
     * @param samples: baseband samples at 9600 Hz.
     * @param len: number of samples.
     * @return true if a valid packet was decoded during this call.
     */
    bool update(const int16_t *samples, size_t len);

    /**
     * Feed an audio data block to the receiver.
     *
     * @param block: block of baseband audio at 9600 Hz.
     * @return true if a valid packet was decoded during this call.
     */
    bool update(dataBlock_t block);

    /**
     * Install a raw frame observer.
     *
     * The callback runs inside update() for every AX.25 frame that passes
     * the frame check sequence, before APRS parsing. The frame excludes its
     * two-byte FCS and remains owned by the receiver. Passing nullptr removes
     * the observer. The observer is kept across reset().
     *
     * @param callback: observer to install, or nullptr to remove it.
     */
    void setFrameCallback(FrameCallback callback);

    /**
     * Get the packet decoded since the last call to this method.
     *
     * @param out: destination for the packet.
     * @return true if a packet was available, false otherwise.
     */
    bool getPacket(AprsPacket &out);

    /**
     * Return the digital carrier detect state.
     *
     * @return true if a carrier is detected, false otherwise.
     */
    bool carrierDetected() const;

private:
    Demodulator demodulator;     ///< AFSK1200 demodulator and HDLC decoder.
    AprsPacket pending;          ///< Last decoded and unconsumed packet.
    FrameCallback frameCallback; ///< Raw frame observer, or nullptr.
    bool hasPending;             ///< True when pending holds a packet.
};

} // namespace aprs

#endif // APRS_RX_HPP
