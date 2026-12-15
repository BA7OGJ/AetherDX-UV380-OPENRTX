/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "protocols/DMR/BPTC19696.h"
#include "protocols/DMR/DMRCRC.h"
#include "protocols/DMR/DMRFullLC.h"
#include "protocols/DMR/DMRLC.h"
#include "protocols/DMR/DMRShortLC.h"
#include "protocols/DMR/DMREmbeddedData.h"
#include "protocols/DMR/DMRSlotType.h"
#include "protocols/DMR/Hamming.h"
#include "protocols/DMR/QR1676.h"
#include "protocols/DMR/RS129.h"
#include "protocols/DMR/dmrDefines.h"
#include "protocols/DMR/dmrUtils.h"

using HammingEncode = void (*)(bool *);
using HammingDecode = bool (*)(bool *);

static struct DMRLC makeTestLc(void)
{
    struct DMRLC lc {
    };

    DMRLC3(FLCO_USER_USER, 0x123456U, 0xABCDEFU, &lc);
    lc.FID = 16U;
    lc.options = 0x5AU;
    lc.PF = true;
    lc.R = true;

    return lc;
}

static bool lcFieldsEqual(const struct DMRLC &lhs, const struct DMRLC &rhs)
{
    return (lhs.PF == rhs.PF) && (lhs.R == rhs.R) && (lhs.FLCO == rhs.FLCO)
        && (lhs.FID == rhs.FID) && (lhs.options == rhs.options)
        && (lhs.srcId == rhs.srcId) && (lhs.dstId == rhs.dstId);
}

static void checkHammingCode(size_t dataBits, size_t totalBits,
                             HammingEncode encode, HammingDecode decode)
{
    std::array<bool, 24> codeword{};

    for (size_t i = 0U; i < dataBits; i++) {
        codeword[i] = ((i * 3U + 1U) % 5U) == 0U;
    }

    encode(codeword.data());

    std::array<bool, 24> decoded = codeword;
    decode(decoded.data());

    for (size_t i = 0U; i < totalBits; i++) {
        REQUIRE(decoded[i] == codeword[i]);
    }

    for (size_t bit = 0U; bit < totalBits; bit++) {
        std::array<bool, 24> corrupted = codeword;
        corrupted[bit] = !corrupted[bit];

        REQUIRE(decode(corrupted.data()));

        for (size_t i = 0U; i < totalBits; i++) {
            REQUIRE(corrupted[i] == codeword[i]);
        }
    }
}

static void flipBptcBit(std::array<unsigned char, 33> &frame, unsigned int bit)
{
    if (bit < 96U) {
        frame[bit / 8U] ^= static_cast<unsigned char>(0x80U >> (bit % 8U));
    } else if (bit < 98U) {
        frame[12U] ^= static_cast<unsigned char>(0x80U >> (bit - 96U));
    } else if (bit < 100U) {
        frame[20U] ^= static_cast<unsigned char>(0x02U >> (bit - 98U));
    } else {
        unsigned int offset = bit - 100U;
        frame[21U + (offset / 8U)] ^=
            static_cast<unsigned char>(0x80U >> (offset % 8U));
    }
}

TEST_CASE("DMR bit packing helpers round trip", "[dmr][utils]")
{
    for (unsigned int value = 0U; value < 256U; value++) {
        std::array<bool, 8> bits{};
        uint8_t packed = 0U;

        dmrUtils_byteToBitsBE(static_cast<unsigned char>(value), bits.data());
        dmrUtils_bitsToByteBE(bits.data(), &packed);
        REQUIRE(packed == static_cast<uint8_t>(value));

        dmrUtils_byteToBitsLE(static_cast<unsigned char>(value), bits.data());
        dmrUtils_bitsToByteLE(bits.data(), &packed);
        REQUIRE(packed == static_cast<uint8_t>(value));
    }

    const unsigned char lhs[2] = { 0x00U, 0xFFU };
    const unsigned char rhs[2] = { 0xFFU, 0x00U };

    REQUIRE(dmrUtils_compare(lhs, rhs, 2U) == 16U);
    REQUIRE(dmrUtils_compare(lhs, lhs, 2U) == 0U);
}

TEST_CASE("DMR CRC check values and append/check round trips", "[dmr][crc]")
{
    const unsigned char message[9] = { '1', '2', '3', '4', '5',
                                       '6', '7', '8', '9' };

    SECTION("CRC-8 check value for ASCII 123456789")
    {
        REQUIRE(DMRCRC_crc8(message, 9U) == 0xF4U);
    }

    SECTION("CCITT-16 reflected append and check")
    {
        std::array<unsigned char, 11> buffer{};
        std::memcpy(buffer.data(), message, 9U);

        DMRCRC_addCCITT161(buffer.data(), 11U);

        REQUIRE(buffer[9] == 0x6EU);
        REQUIRE(buffer[10] == 0x90U);
        REQUIRE(DMRCRC_checkCCITT161(buffer.data(), 11U));

        buffer[0] ^= 0x01U;
        REQUIRE_FALSE(DMRCRC_checkCCITT161(buffer.data(), 11U));
    }

    SECTION("CCITT-16 non-reflected append and check")
    {
        std::array<unsigned char, 11> buffer{};
        std::memcpy(buffer.data(), message, 9U);

        DMRCRC_addCCITT162(buffer.data(), 11U);

        REQUIRE(buffer[9] == 0xCEU);
        REQUIRE(buffer[10] == 0x3CU);
        REQUIRE(DMRCRC_checkCCITT162(buffer.data(), 11U));

        buffer[0] ^= 0x01U;
        REQUIRE_FALSE(DMRCRC_checkCCITT162(buffer.data(), 11U));
    }

    SECTION("Five-bit CRC over nine data bytes")
    {
        const unsigned char data[9] = { 0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U };
        bool bits[72]{};
        unsigned int checksum = 0U;

        for (size_t i = 0U; i < 9U; i++) {
            dmrUtils_byteToBitsBE(data[i], bits + (i * 8U));
        }

        DMRCRC_encodeFiveBit(bits, &checksum);

        REQUIRE(checksum == (36U % 31U));
        REQUIRE(DMRCRC_checkFiveBit(bits, checksum));
        REQUIRE_FALSE(DMRCRC_checkFiveBit(bits, 6U));
    }
}

TEST_CASE("Hamming codes round trip and correct single-bit errors",
          "[dmr][hamming]")
{
    SECTION("Hamming (15,11,3) variant 1")
    {
        checkHammingCode(11U, 15U, Hamming_encode15113_1,
                         Hamming_decode15113_1);
    }

    SECTION("Hamming (15,11,3) variant 2")
    {
        checkHammingCode(11U, 15U, Hamming_encode15113_2,
                         Hamming_decode15113_2);
    }

    SECTION("Hamming (13,9,3)")
    {
        checkHammingCode(9U, 13U, Hamming_encode1393, Hamming_decode1393);
    }

    SECTION("Hamming (10,6,3)")
    {
        checkHammingCode(6U, 10U, Hamming_encode1063, Hamming_decode1063);
    }

    SECTION("Hamming (16,11,4)")
    {
        checkHammingCode(11U, 16U, Hamming_encode16114, Hamming_decode16114);
    }

    SECTION("Hamming (17,12,3)")
    {
        checkHammingCode(12U, 17U, Hamming_encode17123, Hamming_decode17123);
    }
}

TEST_CASE("DMR RS(12,9) encodes and checks LC words", "[dmr][rs129]")
{
    // LC message (dstId 9, srcId 1) from OpenGD77's VH_DMO1K voice LC header.
    const std::array<unsigned char, 9> message = { 0x00U, 0x00U, 0x00U,
                                                   0x00U, 0x00U, 0x09U,
                                                   0x00U, 0x00U, 0x01U };
    std::array<unsigned char, 4> parity{};
    std::array<unsigned char, 12> codeword{};

    RS129_encode(message.data(), 9U, parity.data());

    REQUIRE(parity[0] == 0xC4U);
    REQUIRE(parity[1] == 0xD7U);
    REQUIRE(parity[2] == 0x46U);

    std::memcpy(codeword.data(), message.data(), message.size());
    codeword[9] = parity[2];
    codeword[10] = parity[1];
    codeword[11] = parity[0];

    REQUIRE(RS129_check(codeword.data()));

    for (size_t i = 0U; i < codeword.size(); i++) {
        std::array<unsigned char, 12> corrupted = codeword;
        corrupted[i] ^= 0x01U;
        REQUIRE_FALSE(RS129_check(corrupted.data()));
    }
}

TEST_CASE("BPTC(196,96) round trips and corrects single-bit errors",
          "[dmr][bptc]")
{
    std::array<unsigned char, 12> payload{};
    std::array<unsigned char, 33> encoded{};
    std::array<unsigned char, 12> decoded{};

    for (size_t i = 0U; i < payload.size(); i++) {
        payload[i] = static_cast<unsigned char>((i * 37U + 5U) & 0xFFU);
    }

    BPTC19696_init();
    BPTC19696_encode(payload.data(), encoded.data());
    BPTC19696_decode(encoded.data(), decoded.data());

    REQUIRE(decoded == payload);

    for (unsigned int bit = 0U; bit < 196U; bit++) {
        std::array<unsigned char, 33> corrupted = encoded;

        flipBptcBit(corrupted, bit);
        BPTC19696_decode(corrupted.data(), decoded.data());

        REQUIRE(decoded == payload);
    }
}

TEST_CASE("QR(16,7) round trips and corrects single-bit errors",
          "[dmr][qr1676]")
{
    for (unsigned int value = 0U; value < 128U; value++) {
        const unsigned char expected = static_cast<unsigned char>(value << 1);
        std::array<unsigned char, 2> data = {
            static_cast<unsigned char>(value << 1), 0U
        };

        CQR1676_encode(data.data());

        // Bit zero of the decoded byte is the codeword parity bit, not data.
        REQUIRE((CQR1676_decode(data.data()) & 0xFEU) == (expected & 0xFEU));

        for (unsigned int bit = 0U; bit < 16U; bit++) {
            std::array<unsigned char, 2> corrupted = data;
            corrupted[bit / 8U] ^= static_cast<unsigned char>(0x80U
                                                              >> (bit % 8U));

            REQUIRE((CQR1676_decode(corrupted.data()) & 0xFEU)
                    == (expected & 0xFEU));
        }
    }
}

TEST_CASE("DMR slot type round trips and matches upstream vector",
          "[dmr][slottype]")
{
    SECTION("OpenGD77 VH_DMO1K slot type")
    {
        uint32_t colorCode = 0U;
        uint32_t dataType = 0U;

        DMRSlotType_decode(VH_DMO1K + 1U, &colorCode, &dataType);

        REQUIRE(colorCode == 1U);
        REQUIRE(dataType == DT_VOICE_LC_HEADER);
    }

    SECTION("All color codes and data types round trip")
    {
        for (uint32_t colorCode = 0U; colorCode < 16U; colorCode++) {
            for (uint32_t dataType = 0U; dataType < 16U; dataType++) {
                std::array<uint8_t, 33> frame{};
                uint32_t decodedColorCode = 0U;
                uint32_t decodedDataType = 0U;

                DMRSlotType_encode(colorCode, dataType, frame.data());
                DMRSlotType_decode(frame.data(), &decodedColorCode,
                                   &decodedDataType);

                REQUIRE(decodedColorCode == colorCode);
                REQUIRE(decodedDataType == dataType);
            }
        }
    }
}

TEST_CASE("DMR LC byte and bit conversion wraps fields", "[dmr][lc]")
{
    struct DMRLC lc = makeTestLc();
    std::array<unsigned char, 12> bytes{};
    bool bits[72]{};
    struct DMRLC decoded {
    };

    DMRLC_getDataFromBytes(bytes.data(), &lc);
    REQUIRE(bytes[0] == 0xC3U);
    REQUIRE(bytes[1] == 0x10U);
    REQUIRE(bytes[2] == 0x5AU);
    REQUIRE(bytes[3] == 0xABU);
    REQUIRE(bytes[4] == 0xCDU);
    REQUIRE(bytes[5] == 0xEFU);
    REQUIRE(bytes[6] == 0x12U);
    REQUIRE(bytes[7] == 0x34U);
    REQUIRE(bytes[8] == 0x56U);

    DMRLCfromBytes(bytes.data(), &decoded);
    REQUIRE(lcFieldsEqual(lc, decoded));

    DMRLC_getDataFromBits(bits, &lc);
    DMRLCfromBits(bits, &decoded);
    REQUIRE(lcFieldsEqual(lc, decoded));

    DMRLC0(&decoded);
    REQUIRE(decoded.PF == false);
    REQUIRE(decoded.R == false);
    REQUIRE(decoded.FLCO == FLCO_GROUP);
    REQUIRE(decoded.FID == 0U);
    REQUIRE(decoded.options == 0U);
    REQUIRE(decoded.srcId == 0U);
    REQUIRE(decoded.dstId == 0U);
}

TEST_CASE("DMR Full LC round trips and matches upstream VH_DMO1K vector",
          "[dmr][lc][bptc][rs129]")
{
    SECTION("Full LC encode/decode round trip")
    {
        const unsigned char types[2] = { DT_VOICE_LC_HEADER,
                                         DT_TERMINATOR_WITH_LC };
        struct DMRLC lc = makeTestLc();

        for (size_t i = 0U; i < 2U; i++) {
            std::array<unsigned char, 33> frame{};
            struct DMRLC decoded {
            };

            REQUIRE(DMRFullLC_encode(&lc, frame.data(), types[i]));
            REQUIRE(DMRFullLC_decode(frame.data(), types[i], &decoded));
            REQUIRE(lcFieldsEqual(lc, decoded));
            REQUIRE(RS129_check(decoded.rawData));
        }
    }

    SECTION("OpenGD77 VH_DMO1K voice LC header vector")
    {
        struct DMRLC lc {
        };
        std::array<unsigned char, 12> expectedRaw = { 0x00U, 0x00U, 0x00U,
                                                      0x00U, 0x00U, 0x09U,
                                                      0x00U, 0x00U, 0x01U,
                                                      0x46U, 0xD7U, 0xC4U };

        REQUIRE(DMRFullLC_decode(VH_DMO1K + 1U, DT_VOICE_LC_HEADER, &lc));
        REQUIRE(lc.PF == false);
        REQUIRE(lc.R == false);
        REQUIRE(lc.FLCO == FLCO_GROUP);
        REQUIRE(lc.FID == 0U);
        REQUIRE(lc.options == 0U);
        REQUIRE(lc.srcId == 1U);
        REQUIRE(lc.dstId == 9U);
        REQUIRE(std::memcmp(lc.rawData, expectedRaw.data(), expectedRaw.size())
                == 0);

        std::array<unsigned char, 33> frame{};
        std::memcpy(frame.data(), VH_DMO1K + 1U, frame.size());

        struct DMRLC encodeLc {
        };
        encodeLc.FLCO = FLCO_GROUP;
        encodeLc.srcId = 1U;
        encodeLc.dstId = 9U;

        REQUIRE(DMRFullLC_encode(&encodeLc, frame.data(), DT_VOICE_LC_HEADER));
        REQUIRE(std::memcmp(frame.data(), VH_DMO1K + 1U, frame.size()) == 0);
    }

    SECTION("OpenGD77 VT_DMO1K terminator vector")
    {
        struct DMRLC lc {
        };

        REQUIRE(DMRFullLC_decode(VT_DMO1K + 1U, DT_TERMINATOR_WITH_LC, &lc));
        REQUIRE(lc.FLCO == FLCO_GROUP);
        REQUIRE(lc.srcId == 1U);
        REQUIRE(lc.dstId == 9U);
    }
}

TEST_CASE("DMR Short LC round trips", "[dmr][lc][shortlc]")
{
    const unsigned char inputs[3][5] = {
        { 0x00U, 0x00U, 0x00U, 0x00U, 0x00U },
        { 0x03U, 0x00U, 0x00U, 0x12U, 0x34U },
        { 0x0FU, 0xFFU, 0xFFU, 0xFFU, 0xF0U },
    };

    for (size_t i = 0U; i < 3U; i++) {
        std::array<unsigned char, 9> encoded{};
        std::array<unsigned char, 5> decoded{};

        DMRShortLC_encode(inputs[i], encoded.data());
        REQUIRE(DMRShortLC_decode(encoded.data(), decoded.data()));

        for (size_t j = 0U; j < 5U; j++) {
            REQUIRE(decoded[j] == inputs[i][j]);
        }
    }
}

TEST_CASE("DMR embedded LC round trips through four bursts",
          "[dmr][lc][embedded]")
{
    struct DMRLC lc = makeTestLc();
    const unsigned char lcss[4] = { 1U, 3U, 3U, 2U };
    std::array<std::array<unsigned char, DMR_FRAME_LENGTH_BYTES>, 4> segments{};

    DMREmbeddedData_initEmbeddedDataBuffers();
    DMREmbeddedData_reset();
    DMREmbeddedData_setLC(&lc);
    REQUIRE(DMREmbeddedData_isValid());
    REQUIRE(DMREmbeddedData_getFLCO() == FLCO_USER_USER);

    for (size_t i = 0U; i < 4U; i++) {
        const unsigned char sequence = static_cast<unsigned char>(i + 1U);

        REQUIRE(DMREmbeddedData_getData(segments[i].data(), sequence)
                == lcss[i]);
    }

    DMREmbeddedData_initEmbeddedDataBuffers();
    DMREmbeddedData_reset();

    struct DMRLC invalidLc {
    };
    REQUIRE_FALSE(DMREmbeddedData_getLC(&invalidLc));

    for (size_t i = 0U; i < 4U; i++) {
        const bool complete = DMREmbeddedData_addData(segments[i].data(),
                                                      lcss[i]);
        REQUIRE(complete == (i == 3U));
    }

    REQUIRE(DMREmbeddedData_isValid());

    struct DMRLC decoded {
    };
    REQUIRE(DMREmbeddedData_getLC(&decoded));
    REQUIRE(lcFieldsEqual(lc, decoded));

    std::array<unsigned char, 9> raw{};
    const unsigned char expectedRaw[9] = { 0xC3U, 0x10U, 0x5AU, 0xABU, 0xCDU,
                                           0xEFU, 0x12U, 0x34U, 0x56U };

    REQUIRE(DMREmbeddedData_getRawData(raw.data()));
    REQUIRE(std::memcmp(raw.data(), expectedRaw, raw.size()) == 0);
}
