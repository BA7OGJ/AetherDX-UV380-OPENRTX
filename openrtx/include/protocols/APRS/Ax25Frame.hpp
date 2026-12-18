/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AX25FRAME_HPP
#define AX25FRAME_HPP

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstddef>
#include <cstdint>

namespace aprs
{

/**
 * Compute the AX.25 frame check sequence, which is a CRC-16/X.25.
 *
 * The polynomial is 0x1021, the initial value is 0xFFFF and the result is
 * transmitted complemented and least significant byte first, exactly as
 * required by the AX.25 specification.
 *
 * @param data: pointer to the data to be checksummed.
 * @param len: number of bytes to process.
 * @return the complemented frame check sequence.
 */
uint16_t ax25Fcs(const uint8_t *data, const size_t len);

/**
 * Encode one arbitrary AX.25 frame into an HDLC bit stream.
 *
 * The input is an AX.25 frame without its two-byte frame check sequence.
 * The frame check sequence is appended, the frame is optionally preceded by
 * opening HDLC flags and terminated by a closing flag, and bit stuffing is
 * applied. Bits are packed most significant bit first, as in
 * Ax25Frame::encode(), and can be fed directly to the AFSK modulator.
 *
 * @param frame: AX.25 frame bytes, FCS excluded.
 * @param len: number of frame bytes, at least one.
 * @param out: destination buffer, zeroed before use.
 * @param maxBytes: destination buffer size in bytes.
 * @param preambleFlags: number of opening flags, at least one.
 * @return number of bytes written, zero on invalid arguments or overflow.
 */
size_t ax25EncodeFrame(const uint8_t *frame, size_t len, uint8_t *out,
                       size_t maxBytes, uint8_t preambleFlags = 1);

/**
 * Encoder for AX.25 unnumbered information (UI) frames.
 *
 * A frame is laid out as destination address, source address, optional
 * digipeater addresses, control field 0x03, PID field 0xF0, information field
 * and frame check sequence. Encoding wraps those bytes in HDLC flags and
 * applies bit stuffing, producing the exact bit sequence handed over to the
 * AFSK modulator.
 */
class Ax25Frame
{
public:
    static constexpr size_t MAX_INFO_SIZE = 256; ///< Largest info field.
    static constexpr size_t MAX_ADDRESSES =
        8; ///< Destination, source and digipeaters.
    static constexpr size_t ADDRESS_SIZE = 7; ///< Encoded size of one address.
    static constexpr size_t MAX_FRAME_SIZE = (MAX_ADDRESSES * ADDRESS_SIZE) + 2
                                           + MAX_INFO_SIZE;
    static constexpr size_t MAX_BITS = (MAX_FRAME_SIZE + 4)
                                     * 10; ///< Worst case bit stuffing.

    /** Constructor. */
    Ax25Frame();

    /** Clear all addresses and the information field. */
    void reset();

    /**
     * Set the destination address.
     *
     * @param callsign: null terminated callsign, at most six characters.
     * @param ssid: secondary station identifier, in range 0 - 15.
     * @return true on success, false on invalid arguments.
     */
    bool setDestination(const char *callsign, const uint8_t ssid);

    /**
     * Set the source address.
     *
     * @param callsign: null terminated callsign, at most six characters.
     * @param ssid: secondary station identifier, in range 0 - 15.
     * @return true on success, false on invalid arguments.
     */
    bool setSource(const char *callsign, const uint8_t ssid);

    /**
     * Append a digipeater address, after the destination and the source.
     *
     * @param callsign: null terminated callsign, at most six characters.
     * @param ssid: secondary station identifier, in range 0 - 15.
     * @param repeated: true to mark the address as already repeated.
     * @return true on success, false on invalid arguments.
     */
    bool addDigipeater(const char *callsign, const uint8_t ssid,
                       const bool repeated = false);

    /**
     * Set the information field from a binary buffer.
     *
     * @param data: pointer to the payload.
     * @param len: payload length, at most MAX_INFO_SIZE bytes.
     * @return true on success, false on invalid arguments.
     */
    bool setInfo(const uint8_t *data, const size_t len);

    /**
     * Set the information field from a null terminated string.
     *
     * @param text: payload text.
     * @return true on success, false on invalid arguments.
     */
    bool setInfo(const char *text);

    /**
     * Encode the frame into an HDLC bit stream, flags included.
     *
     * Bits are packed most significant bit first, the output buffer is zeroed
     * before use. The stream starts with the requested number of opening
     * flags, which the receiver uses to acquire bit synchronisation, and ends
     * with a single closing flag.
     *
     * @param out: destination buffer.
     * @param maxBytes: destination buffer size in bytes.
     * @param preambleFlags: number of opening flags, at least one.
     * @return number of bytes written, zero on error.
     */
    size_t encode(uint8_t *out, const size_t maxBytes,
                  const uint8_t preambleFlags = 1);

private:
    /**
     * Encode one address into its seven bytes.
     *
     * @param callsign: null terminated callsign.
     * @param ssid: secondary station identifier.
     * @param repeated: true to set the repeated bit.
     * @param out: destination buffer, ADDRESS_SIZE bytes.
     * @return true on success, false on invalid arguments.
     */
    static bool encodeAddress(const char *callsign, const uint8_t ssid,
                              const bool repeated, uint8_t *out);

    size_t addressesLen;               ///< Bytes used in addresses.
    size_t infoLen;                    ///< Bytes used in info.
    uint8_t addresses[MAX_ADDRESSES
                      * ADDRESS_SIZE]; ///< Encoded addresses, in order.
    uint8_t info[MAX_INFO_SIZE];       ///< Information field.
};

} // namespace aprs

#endif // AX25FRAME_HPP
