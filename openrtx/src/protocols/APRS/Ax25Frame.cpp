/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/Ax25Frame.hpp"
#include <cstring>

namespace aprs
{

static constexpr uint8_t HDLC_FLAG = 0x7E; ///< HDLC flag sequence.
static constexpr uint8_t CTRL_UI =
    0x03; ///< Control field, unnumbered information.
static constexpr uint8_t PID_NONE = 0xF0; ///< Protocol identifier, no layer 3.

/**
 * Bit-packed writer, most significant bit first.
 */
class BitWriter
{
public:
    BitWriter(uint8_t *buf, const size_t capacity) :
        data(buf), capacity(capacity), bitPos(0), overflow(false)
    {
    }

    void put(const uint8_t bit)
    {
        if (bitPos >= (capacity * 8)) {
            overflow = true;
            return;
        }

        if (bit != 0)
            data[bitPos >> 3] |= (0x80 >> (bitPos & 0x07));

        bitPos++;
    }

    size_t length() const
    {
        return bitPos;
    }
    size_t bytes() const
    {
        return (bitPos + 7) / 8;
    }
    bool ok() const
    {
        return overflow == false;
    }

private:
    uint8_t *data;
    size_t capacity;
    size_t bitPos;
    bool overflow;
};

/**
 * Update an AX.25 frame check sequence with one byte.
 *
 * @param crc: running CRC-16/X.25 value.
 * @param byte: byte to process.
 * @return the updated value.
 */
static uint16_t crcUpdate(uint16_t crc, const uint8_t byte)
{
    crc ^= byte;

    for (uint8_t b = 0; b < 8; b++) {
        if (crc & 0x0001)
            crc = (crc >> 1) ^ 0x8408;
        else
            crc >>= 1;
    }

    return crc;
}

/**
 * Write an HDLC flag, least significant bit first.
 *
 * @param writer: destination bit writer.
 */
static void emitFlag(BitWriter &writer)
{
    for (uint8_t b = 0; b < 8; b++)
        writer.put((HDLC_FLAG >> b) & 0x01);
}

/**
 * Write one frame byte, least significant bit first, applying bit stuffing.
 *
 * @param writer: destination bit writer.
 * @param ones: running count of consecutive one bits, updated in place.
 * @param byte: byte to write.
 */
static void emitByte(BitWriter &writer, uint8_t &ones, const uint8_t byte)
{
    for (uint8_t b = 0; b < 8; b++) {
        const uint8_t bit = (byte >> b) & 0x01;
        writer.put(bit);

        if (bit != 0) {
            if (++ones == 5) {
                writer.put(0);
                ones = 0;
            }
        } else {
            ones = 0;
        }
    }
}

uint16_t ax25Fcs(const uint8_t *data, const size_t len)
{
    if (data == nullptr)
        return 0xFFFF;

    uint16_t crc = 0xFFFF;

    for (size_t i = 0; i < len; i++)
        crc = crcUpdate(crc, data[i]);

    return crc ^ 0xFFFF;
}

size_t ax25EncodeFrame(const uint8_t *frame, const size_t len, uint8_t *out,
                       const size_t maxBytes, const uint8_t preambleFlags)
{
    if ((frame == nullptr) || (len == 0U) || (out == nullptr)
        || (maxBytes == 0U) || (preambleFlags == 0U))
        return 0;

    memset(out, 0x00, maxBytes);

    BitWriter writer(out, maxBytes);
    uint8_t ones = 0;
    uint16_t crc = 0xFFFF;

    for (uint8_t i = 0; i < preambleFlags; i++)
        emitFlag(writer);

    for (size_t i = 0; i < len; i++) {
        crc = crcUpdate(crc, frame[i]);
        emitByte(writer, ones, frame[i]);
    }

    const uint16_t fcs = crc ^ 0xFFFF;
    emitByte(writer, ones, static_cast<uint8_t>(fcs & 0xFF));
    emitByte(writer, ones, static_cast<uint8_t>((fcs >> 8) & 0xFF));
    emitFlag(writer);

    if (writer.ok() == false)
        return 0;

    return writer.bytes();
}

Ax25Frame::Ax25Frame() : addressesLen(0), infoLen(0)
{
    memset(addresses, 0x00, sizeof(addresses));
    memset(info, 0x00, sizeof(info));
}

void Ax25Frame::reset()
{
    addressesLen = 0;
    infoLen = 0;
    memset(addresses, 0x00, sizeof(addresses));
    memset(info, 0x00, sizeof(info));
}

bool Ax25Frame::encodeAddress(const char *callsign, const uint8_t ssid,
                              const bool repeated, uint8_t *out)
{
    if ((callsign == nullptr) || (out == nullptr) || (ssid > 0x0F))
        return false;

    const size_t len = strlen(callsign);

    if ((len == 0) || (len > 6))
        return false;

    for (size_t i = 0; i < 6; i++) {
        char c = (i < len) ? callsign[i] : ' ';

        if ((c >= 'a') && (c <= 'z'))
            c = static_cast<char>(c - 'a' + 'A');

        out[i] = static_cast<uint8_t>(c) << 1;
    }

    out[6] = static_cast<uint8_t>(0x60 | ((ssid & 0x0F) << 1)
                                  | (repeated ? 0x80 : 0x00));
    return true;
}

bool Ax25Frame::setDestination(const char *callsign, const uint8_t ssid)
{
    uint8_t encoded[ADDRESS_SIZE];

    if (encodeAddress(callsign, ssid, false, encoded) == false)
        return false;

    memcpy(&addresses[0], encoded, ADDRESS_SIZE);
    addressesLen = ADDRESS_SIZE;
    return true;
}

bool Ax25Frame::setSource(const char *callsign, const uint8_t ssid)
{
    uint8_t encoded[ADDRESS_SIZE];

    if (addressesLen < ADDRESS_SIZE)
        return false;

    if (encodeAddress(callsign, ssid, false, encoded) == false)
        return false;

    memcpy(&addresses[ADDRESS_SIZE], encoded, ADDRESS_SIZE);
    addressesLen = 2 * ADDRESS_SIZE;
    return true;
}

bool Ax25Frame::addDigipeater(const char *callsign, const uint8_t ssid,
                              const bool repeated)
{
    uint8_t encoded[ADDRESS_SIZE];

    if (addressesLen < (2 * ADDRESS_SIZE))
        return false;

    if ((addressesLen / ADDRESS_SIZE) >= MAX_ADDRESSES)
        return false;

    if (encodeAddress(callsign, ssid, repeated, encoded) == false)
        return false;

    memcpy(&addresses[addressesLen], encoded, ADDRESS_SIZE);
    addressesLen += ADDRESS_SIZE;
    return true;
}

bool Ax25Frame::setInfo(const uint8_t *data, const size_t len)
{
    if ((data == nullptr) || (len > MAX_INFO_SIZE))
        return false;

    memcpy(info, data, len);
    infoLen = len;
    return true;
}

bool Ax25Frame::setInfo(const char *text)
{
    if (text == nullptr)
        return false;

    const size_t len = strlen(text);

    if (len > MAX_INFO_SIZE)
        return false;

    memcpy(info, text, len);
    infoLen = len;
    return true;
}

size_t Ax25Frame::encode(uint8_t *out, const size_t maxBytes,
                         const uint8_t preambleFlags)
{
    if ((out == nullptr) || (maxBytes == 0) || (preambleFlags == 0))
        return 0;

    /* Destination and source addresses are mandatory. */
    if (addressesLen < (2 * ADDRESS_SIZE))
        return 0;

    memset(out, 0x00, maxBytes);

    BitWriter writer(out, maxBytes);
    uint8_t ones = 0;
    uint16_t crc = 0xFFFF;

    /* Opening flags, bit stuffing does not apply to them. */
    for (uint8_t i = 0; i < preambleFlags; i++)
        emitFlag(writer);

    /*
     * Address field: the last address carries the extension bit, which is set
     * here so that the caller does not have to care about it.
     */
    for (size_t i = 0; i < addressesLen; i++) {
        uint8_t byte = addresses[i];

        if (i == (addressesLen - 1))
            byte |= 0x01;

        crc = crcUpdate(crc, byte);
        emitByte(writer, ones, byte);
    }

    crc = crcUpdate(crc, CTRL_UI);
    emitByte(writer, ones, CTRL_UI);

    crc = crcUpdate(crc, PID_NONE);
    emitByte(writer, ones, PID_NONE);

    for (size_t i = 0; i < infoLen; i++) {
        crc = crcUpdate(crc, info[i]);
        emitByte(writer, ones, info[i]);
    }

    /* Frame check sequence, complemented and least significant byte first. */
    const uint16_t fcs = crc ^ 0xFFFF;
    emitByte(writer, ones, static_cast<uint8_t>(fcs & 0xFF));
    emitByte(writer, ones, static_cast<uint8_t>((fcs >> 8) & 0xFF));

    /* Closing flag. */
    emitFlag(writer);

    if (writer.ok() == false)
        return 0;

    return writer.bytes();
}

} // namespace aprs
