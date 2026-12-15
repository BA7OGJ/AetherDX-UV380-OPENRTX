/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * SPDX-FileCopyrightText: Copyright (C) 2019 Kai Ludwig, DG4KLU
 * SPDX-FileCopyrightText: Copyright (C) 2020-2025 Roger Clark, VK3KYY / G4KYF
 * SPDX-FileCopyrightText: Copyright (C) 2020-2025 Daniel Caujolle-Bert, F1RMB
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The DMR data and status interface is adapted from the OpenGD77 MD-UV380
 * firmware, application/source/hardware/HR-C6000.c. The original OpenGD77
 * notice is preserved below; reuse here is with permission of the OpenGD77
 * maintainer.
 */

/*
 * Copyright (C) 2019      Kai Ludwig, DG4KLU
 * Copyright (C) 2020-2025 Roger Clark, VK3KYY / G4KYF
 *                         Daniel Caujolle-Bert, F1RMB
 *
 *
 * Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer
 *    in the documentation and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * 4. Use of this source code or binary releases for commercial purposes is strictly forbidden. This includes, without limitation,
 *    incorporation in a commercial product or incorporation into a product or project which allows commercial use.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE
 * USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 */

#ifndef HRC6000_H
#define HRC6000_H

#include "core/datatypes.h"
#include "drivers/baseband/HR_Cx000.h"

enum class C6000_SpiOpModes : uint8_t
{
    AUX    = 1,     ///< Auxiliary configuration registers.
    DATA   = 2,     ///< Write TX data register and read RX data register.
    SOUND  = 3,     ///< Voice prompt sample register.
    CONFIG = 4,     ///< Main configuration registers.
    AMBE3K = 5,     ///< AMBE3000 configuration register.
    DATA_R = 6,     ///< Write RX data register and read TX data register.
    AMBE1K = 7      ///< AMBE1000 configuration register.
};

class HR_C6000 : public HR_Cx000 < C6000_SpiOpModes >
{
public:

    static constexpr size_t DMR_LC_SIZE   = 12; ///< DMR LC size in bytes.
    static constexpr size_t DMR_AMBE_SIZE = 27; ///< DMR AMBE frame size.

    /**
     * Received DMR status, decoded from U_SPI page 0x04 register 0x51.
     * Reference: OpenGD77 HR-C6000.c, hrc6000SysReceivedDataInt().
     */
    struct DmrRxStatus
    {
        uint8_t dataType;   ///< Data type or voice frame sequence number.
        uint8_t syncClass;  ///< Received sync class.
        bool crcValid;      ///< True if the received CRC is valid.
        bool privacy;       ///< Privacy indicator.
    };

    /**
     * Received DMR CACH status, decoded from U_SPI page 0x04 register 0x52.
     * Reference: OpenGD77 HR-C6000.c, hrc6000SysInterruptHandler().
     */
    struct DmrCach
    {
        uint8_t colorCode;  ///< Received color code.
        uint8_t timeSlot;   ///< CACH time slot indicator.
    };

    /**
     * Received DMR sync type, from U_SPI page 0x04 register 0x5F bits 1:0.
     * Reference: OpenGD77 HR-C6000.c, hrc6000SysReceivedDataInt().
     */
    enum class DmrSyncType : uint8_t
    {
        MS    = 0,  ///< Mobile station.
        BS    = 1,  ///< Base station / repeater.
        TDMA1 = 2,  ///< TDMA direct mode, timeslot 1.
        TDMA2 = 3   ///< TDMA direct mode, timeslot 2.
    };

    /**
     * Interrupt flags in U_SPI page 0x04 register 0x82.
     * Reference: OpenGD77 HR-C6000.c, hrc6000SysInterruptHandler().
     */
    enum DmrInterrupt : uint8_t
    {
        SEND_REQUEST_REJECTED = 0x80, ///< Transmission request rejected.
        SEND_START            = 0x40, ///< Voice transmission starts.
        SEND_END              = 0x20, ///< Voice transmission ends.
        POST_ACCESS           = 0x10, ///< Access interrupt.
        RECEIVED_DATA         = 0x08, ///< Control frame received.
        RECEIVED_INFORMATION  = 0x04, ///< Service data received.
        ABNORMAL_EXIT         = 0x02, ///< Voice abnormally exited.
        PHYSICAL_LAYER        = 0x01  ///< Physical layer interrupt.
    };

    /**
     * Constructor.
     *
     * @param uSpi: pointer to SPI device for "user" SPI interface.
     * @param uCs: gpioPin object for "user" SPI chip select.
     * @param vSpi: pointer to SPI device for the DMR AMBE "V" interface, or
     *              nullptr when the target does not route it to a data SPI.
     * @param vCs: gpioPin object for the "V" interface chip select.
     */
    HR_C6000(const struct spiDevice *uSpi, const struct gpioPin uCs,
             const struct spiDevice *vSpi = nullptr,
             const struct gpioPin vCs = { nullptr, 0 });

    /**
     * Read the DMR LC from the U_SPI data interface (page 0x02).
     * Reference: OpenGD77 HR-C6000.c, hrc6000HandleLCData().
     *
     * @param lc: buffer for DMR_LC_SIZE bytes.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrLc(uint8_t *lc);

    /**
     * Write the DMR LC to the U_SPI data interface (page 0x02).
     * Reference: OpenGD77 HR-C6000.c, hrc6000SendPcOrTgLCHeader().
     *
     * @param lc: pointer to DMR_LC_SIZE bytes.
     * @return zero on success, a negative error code otherwise.
     */
    int writeDmrLc(const uint8_t *lc);

    /**
     * Read the DMR AMBE frame from the V_SPI data interface (page 0x03).
     * Reference: OpenGD77 HR-C6000.c, hrc6000RxInterruptHandler(), which calls
     * SPI1ReadPageRegByteArray(0x03, 0x00, ..., AMBE_AUDIO_LENGTH).
     *
     * @param ambe: buffer for DMR_AMBE_SIZE bytes.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrAmbe(uint8_t *ambe);

    /**
     * Write the DMR AMBE frame to the V_SPI data interface (page 0x03).
     * Reference: OpenGD77 HR-C6000.c, hrc6000TimeslotInterruptHandler(), which
     * calls SPI1WritePageRegByteArray(0x03, 0x00, ..., AMBE_AUDIO_LENGTH).
     *
     * @param ambe: pointer to DMR_AMBE_SIZE bytes.
     * @return zero on success, a negative error code otherwise.
     */
    int writeDmrAmbe(const uint8_t *ambe);

    /**
     * Configure the DMR color code, stored in the upper nibble of register
     * 0x1F. Reference: OpenGD77 trx.c, trxSetDMRColourCode().
     *
     * @param colorCode: DMR color code, from 0 to 15.
     * @return zero on success, a negative error code otherwise.
     */
    int setDmrColorCode(const uint8_t colorCode);

    /**
     * Read and decode the DMR receive status (register 0x51).
     *
     * @param status: decoded receive status.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrRxStatus(DmrRxStatus &status);

    /**
     * Read the DMR CACH information (register 0x52).
     *
     * @param cach: decoded color code and time slot.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrCach(DmrCach &cach);

    /**
     * Read the received DMR sync type (register 0x5F, bits 1:0).
     *
     * @param syncType: decoded sync type.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrSyncType(DmrSyncType &syncType);

    /**
     * Read the main DMR interrupt flags (register 0x82).
     *
     * @param flags: bit mask of DmrInterrupt values.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrInterruptFlags(uint8_t &flags);

    /**
     * Clear the main DMR interrupt flags selected by the mask (register
     * 0x83). Reference: OpenGD77 HR-C6000.c, hrc6000SysInterruptHandler().
     *
     * @param flags: bit mask of DmrInterrupt values to clear.
     * @return zero on success, a negative error code otherwise.
     */
    int clearDmrInterruptFlags(const uint8_t flags);

    /**
     * Set the main DMR interrupt mask (register 0x81).
     *
     * @param mask: interrupt mask value.
     * @return zero on success, a negative error code otherwise.
     */
    int setDmrInterruptMask(const uint8_t mask);

    /**
     * Read the DMR send-start sub-status (register 0x84).
     *
     * @param status: raw sub-status value.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrSendStartStatus(uint8_t &status);

    /**
     * Read the DMR send-end sub-status (register 0x86).
     *
     * @param status: raw sub-status value.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrSendEndStatus(uint8_t &status);

    /**
     * Read the DMR send-start interrupt mask (register 0x85).
     *
     * @param mask: interrupt mask value.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrSendStartInterruptMask(uint8_t &mask);

    /**
     * Set the DMR send-start interrupt mask (register 0x85).
     *
     * @param mask: interrupt mask value.
     * @return zero on success, a negative error code otherwise.
     */
    int setDmrSendStartInterruptMask(const uint8_t mask);

    /**
     * Read the DMR send-end interrupt mask (register 0x87).
     *
     * @param mask: interrupt mask value.
     * @return zero on success, a negative error code otherwise.
     */
    int readDmrSendEndInterruptMask(uint8_t &mask);

    /**
     * Set the DMR send-end interrupt mask (register 0x87).
     *
     * @param mask: interrupt mask value.
     * @return zero on success, a negative error code otherwise.
     */
    int setDmrSendEndInterruptMask(const uint8_t mask);

    /**
     * Configure CTCSS tone transmission.
     *
     * @param tone: CTCSS tone frequency.
     * @param deviation: CTCSS tone deviation.
     */
    void setTxCtcss(const tone_t tone, const uint8_t deviation);

    /**
     * Configure CTCSS tone detection.
     *
     * @param tone: CTCSS tone frequency.
     */
    void setRxCtcss(const tone_t tone);

    /**
     * Test if RX CTCSS tone has been detected.
     *
     * @return true if RX CTCSS tone has been detected.
     */
    inline bool ctcssDetected()
    {
        uint8_t reg = readCfgRegister(0x93);
        return ((reg & 0x01) != 0) ? true : false;
    }

    /**
     * Disable all tone encode and decode.
     */
    inline void disableTones()
    {
        writeCfgRegister(0xA1, 0x00);     // Disable all tones
    }

    /**
     * Transmit a tone of a given frequency.
     *
     * @param freq: tone frequency in Hz.
     * @param deviation: tone deviation.
     */
    void sendTone(const uint32_t freq, const uint8_t deviation);

private:

    /**
     * Write a register with 16-bit address.
     *
     * @param opMode: "operating mode" specifier, see datasheet for details.
     * @param addr: register address.
     * @param value: value to be written.
     */
    void writeReg16(const C6000_SpiOpModes opMode, const uint16_t addr, const uint8_t value)
    {
        uint8_t data[4];

        data[0] = SPI_FLAGS_EXTD | static_cast< uint8_t >(opMode);
        data[2] = (addr >> 8) & 0x07;
        data[1] = addr & 0xFF;
        data[3] = value;

        ScopedChipSelect cs(uSpi, uCs);
        spi_send(uSpi, data, 4);
    }

    /**
     * Read a register with 16-bit address.
     *
     * @param opMode: "operating mode" specifier, see datasheet for details.
     * @param addr: register address.
     * @return: value read from the register.
     */
    uint8_t readReg16(const C6000_SpiOpModes opMode, const uint16_t addr)
    {
        uint8_t data[3];
        uint8_t value[1];

        data[0] = SPI_FLAGS_READ | SPI_FLAGS_EXTD
                | static_cast< uint8_t >(opMode);
        data[2] = (addr >> 8) & 0x07;
        data[1] = addr & 0xFF;

        ScopedChipSelect cs(uSpi, uCs);
        spi_send(uSpi, data, sizeof(data));
        spi_receive(uSpi, value, 1);

        return value[0];
    }

    /**
     * Write one or more registers through a C6000 SPI interface.
     *
     * The transfer is one page-select header followed by a contiguous block of
     * register values, matching OpenGD77 SPI0WritePageRegByteArray() /
     * SPI1WritePageRegByteArray().
     *
     * @param spi: SPI interface to use.
     * @param cs: chip select line of the interface.
     * @param opMode: page selector.
     * @param addr: first register address.
     * @param values: values to write.
     * @param len: number of values, at most MAX_REG_BLOCK_SIZE.
     * @return zero on success, a negative error code otherwise.
     */
    int writeRegs(const struct spiDevice *spi, const struct gpioPin &cs,
                  const C6000_SpiOpModes opMode, const uint8_t addr,
                  const uint8_t *values, const size_t len);

    /**
     * Read one or more registers through a C6000 SPI interface.
     *
     * The transfer is one read page-select header followed by the register
     * address, then the returned data, matching OpenGD77
     * SPI0ReadPageRegByteArray() / SPI1ReadPageRegByteArray().
     *
     * @param spi: SPI interface to use.
     * @param cs: chip select line of the interface.
     * @param opMode: page selector.
     * @param addr: first register address.
     * @param values: buffer for the read values.
     * @param len: number of values, at most MAX_REG_BLOCK_SIZE.
     * @return zero on success, a negative error code otherwise.
     */
    int readRegs(const struct spiDevice *spi, const struct gpioPin &cs,
                 const C6000_SpiOpModes opMode, const uint8_t addr,
                 uint8_t *values, const size_t len);

    static constexpr size_t MAX_REG_BLOCK_SIZE = DMR_AMBE_SIZE;

    static constexpr uint8_t REG51_DATA_TYPE_MASK  = 0x0F; ///< Bits 7:4.
    static constexpr uint8_t REG51_SYNC_CLASS_MASK = 0x03; ///< Bits 1:0.
    static constexpr uint8_t REG51_PRIVACY_MASK    = 0x08; ///< Bit 3.
    static constexpr uint8_t REG51_CRC_ERROR_MASK  = 0x04; ///< Bit 2.
    static constexpr uint8_t REG52_COLOR_CODE_MASK = 0x0F; ///< Bits 7:4.
    static constexpr uint8_t REG52_TIMESLOT_MASK   = 0x04; ///< Bit 2.
    static constexpr uint8_t REG5F_SYNC_TYPE_MASK  = 0x03; ///< Bits 1:0.
    static constexpr uint8_t REG1F_COLOR_CODE_MASK = 0x0F; ///< Bits 7:4.

    const struct spiDevice *vSpi; ///< SPI device for the DMR AMBE V interface.
    const struct gpioPin vCs;     ///< Chip select for the V interface.
};

#endif /* HRC6000_H */
