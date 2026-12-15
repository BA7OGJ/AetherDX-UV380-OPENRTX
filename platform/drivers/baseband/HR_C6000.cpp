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

#include "core/utils.h"
#include "drivers/baseband/HR_C6000.h"
#include <errno.h>
#include <string.h>

/*
 * Table of HR_C6000 CTCSS tones, used for reverse lookup of tone index to be
 * written in the configuration register. Taken from datasheet at page 90.
 */
static const uint16_t ctcssToneTable[] =
{
    670,  719,  744,  770,  797,  825,  854,
    885,  915,  948,  974,  1000, 1035, 1072,
    1109, 1148, 1188, 1230, 1273, 1318, 1365,
    1413, 1462, 1514, 1567, 1622, 1679, 1738,
    1799, 1862, 1928, 2035, 2107, 2181, 2257,
    2336, 2418, 2503, 693,  625,  1598, 1655,
    1713, 1773, 1835, 1899, 1966, 1995, 2065,
    2291, 2541
};

HR_C6000::HR_C6000(const struct spiDevice *uSpi, const struct gpioPin uCs,
                   const struct spiDevice *vSpi, const struct gpioPin vCs) :
    HR_Cx000< C6000_SpiOpModes >(uSpi, uCs), vSpi(vSpi), vCs(vCs)
{
    if(vSpi != nullptr)
    {
        gpioPin_setMode(&this->vCs, OUTPUT);
        gpioPin_set(&this->vCs);
    }
}

int HR_C6000::writeRegs(const struct spiDevice *spi, const struct gpioPin &cs,
                        const C6000_SpiOpModes opMode, const uint8_t addr,
                        const uint8_t *values, const size_t len)
{
    if(spi == nullptr)
        return -ENODEV;

    if(len > MAX_REG_BLOCK_SIZE)
        return -EINVAL;

    uint8_t data[2 + MAX_REG_BLOCK_SIZE];
    data[0] = static_cast< uint8_t >(opMode);
    data[1] = addr;
    memcpy(data + 2, values, len);

    ScopedChipSelect select(spi, cs);
    return spi_send(spi, data, len + 2);
}

int HR_C6000::readRegs(const struct spiDevice *spi, const struct gpioPin &cs,
                       const C6000_SpiOpModes opMode, const uint8_t addr,
                       uint8_t *values, const size_t len)
{
    if(spi == nullptr)
        return -ENODEV;

    if(len > MAX_REG_BLOCK_SIZE)
        return -EINVAL;

    uint8_t tx[2 + MAX_REG_BLOCK_SIZE] = { 0 };
    uint8_t rx[2 + MAX_REG_BLOCK_SIZE];

    tx[0] = SPI_FLAGS_READ | static_cast< uint8_t >(opMode);
    tx[1] = addr;

    ScopedChipSelect select(spi, cs);
    int ret = spi_transfer(spi, tx, rx, len + 2);
    if(ret < 0)
        return ret;

    memcpy(values, rx + 2, len);
    return 0;
}

int HR_C6000::readDmrLc(uint8_t *lc)
{
    return readRegs(uSpi, uCs, C6000_SpiOpModes::DATA, 0x00,
                    lc, DMR_LC_SIZE);
}

int HR_C6000::writeDmrLc(const uint8_t *lc)
{
    return writeRegs(uSpi, uCs, C6000_SpiOpModes::DATA, 0x00,
                     lc, DMR_LC_SIZE);
}

int HR_C6000::readDmrAmbe(uint8_t *ambe)
{
    return readRegs(vSpi, vCs, C6000_SpiOpModes::SOUND, 0x00,
                    ambe, DMR_AMBE_SIZE);
}

int HR_C6000::writeDmrAmbe(const uint8_t *ambe)
{
    return writeRegs(vSpi, vCs, C6000_SpiOpModes::SOUND, 0x00,
                     ambe, DMR_AMBE_SIZE);
}

int HR_C6000::setDmrColorCode(const uint8_t colorCode)
{
    if(colorCode > REG1F_COLOR_CODE_MASK)
        return -EINVAL;

    uint8_t value = (colorCode & REG1F_COLOR_CODE_MASK) << 4;
    return writeRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x1F, &value, 1);
}

int HR_C6000::readDmrRxStatus(DmrRxStatus &status)
{
    uint8_t reg;
    int ret = readRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x51, &reg, 1);
    if(ret < 0)
        return ret;

    status.dataType  = (reg >> 4) & REG51_DATA_TYPE_MASK;
    status.syncClass = reg & REG51_SYNC_CLASS_MASK;
    status.privacy   = (reg & REG51_PRIVACY_MASK) != 0;
    status.crcValid  = (reg & REG51_CRC_ERROR_MASK) == 0;

    return 0;
}

int HR_C6000::readDmrCach(DmrCach &cach)
{
    uint8_t reg;
    int ret = readRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x52, &reg, 1);
    if(ret < 0)
        return ret;

    cach.colorCode = (reg >> 4) & REG52_COLOR_CODE_MASK;
    cach.timeSlot  = (reg & REG52_TIMESLOT_MASK) >> 2;

    return 0;
}

int HR_C6000::readDmrSyncType(DmrSyncType &syncType)
{
    uint8_t reg;
    int ret = readRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x5F, &reg, 1);
    if(ret < 0)
        return ret;

    syncType = static_cast< DmrSyncType >(reg & REG5F_SYNC_TYPE_MASK);
    return 0;
}

int HR_C6000::readDmrInterruptFlags(uint8_t &flags)
{
    return readRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x82, &flags, 1);
}

int HR_C6000::clearDmrInterruptFlags(const uint8_t flags)
{
    return writeRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x83, &flags, 1);
}

int HR_C6000::setDmrInterruptMask(const uint8_t mask)
{
    return writeRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x81, &mask, 1);
}

int HR_C6000::readDmrSendStartStatus(uint8_t &status)
{
    return readRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x84, &status, 1);
}

int HR_C6000::readDmrSendEndStatus(uint8_t &status)
{
    return readRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x86, &status, 1);
}

int HR_C6000::readDmrSendStartInterruptMask(uint8_t &mask)
{
    return readRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x85, &mask, 1);
}

int HR_C6000::setDmrSendStartInterruptMask(const uint8_t mask)
{
    return writeRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x85, &mask, 1);
}

int HR_C6000::readDmrSendEndInterruptMask(uint8_t &mask)
{
    return readRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x87, &mask, 1);
}

int HR_C6000::setDmrSendEndInterruptMask(const uint8_t mask)
{
    return writeRegs(uSpi, uCs, C6000_SpiOpModes::CONFIG, 0x87, &mask, 1);
}

static uint8_t getToneIndex(const tone_t tone)
{
    uint8_t idx;

    for(idx = 0; idx < ARRAY_SIZE(ctcssToneTable); idx += 1)
    {
        if(ctcssToneTable[idx] == tone)
            break;
    }

    return idx + 1;
}

void HR_C6000::setTxCtcss(const tone_t tone, const uint8_t deviation)
{
    uint8_t index = getToneIndex(tone);
    writeCfgRegister(0xA8, index);        // Set CTCSS tone index
    writeCfgRegister(0xA0, deviation);    // Set CTCSS tone deviation
    writeCfgRegister(0xA1, 0x08);         // Enable CTCSS
}

void HR_C6000::setRxCtcss(const tone_t tone)
{
    uint8_t index = getToneIndex(tone);
    writeCfgRegister(0xA1, 0x08);         // Enable CTCSS
    writeCfgRegister(0xA7, 0x10);         // CTCSS detection threshold, value from datasheet
    writeCfgRegister(0xD3, 0x07);         // CTCSS sampling depth, value from datasheet
    writeCfgRegister(0xD2, 0xD0);
    writeCfgRegister(0xD4, index);        // Tone index
}

void HR_C6000::sendTone(const uint32_t freq, const uint8_t deviation)
{
    uint32_t tone = (freq * 65536) / 32000;

    // Set  DTMF tone osc 1 to frequency of the required tone
    writeReg16(C6000_SpiOpModes::CONFIG, 0x11A, (tone & 0xFF));
    writeReg16(C6000_SpiOpModes::CONFIG, 0x11B, (tone >> 8) & 0xFF);

    // Set  DTMF tone osc 2 to frequency of the required tone
    writeReg16(C6000_SpiOpModes::CONFIG, 0x122, (tone & 0xFF));
    writeReg16(C6000_SpiOpModes::CONFIG, 0x123, (tone >> 8) & 0xFF);

    writeCfgRegister(0xA1, 0x02);         // Enable DTMF
    writeCfgRegister(0xA0, deviation);    // Set DTMF tone deviation
    writeCfgRegister(0xA4, 0xFF);         // Set the tone time to maximum
    writeCfgRegister(0xA3, 0x00);         // Set the tone gap to zero
    writeCfgRegister(0xD1, 0x06);         // Set the number of codes to six
    writeCfgRegister(0xAF, 0x11);         // Set the same code to be sent six times (2 codes per register)
    writeCfgRegister(0xAE, 0x11);
    writeCfgRegister(0xAD, 0x11);
    writeCfgRegister(0x60, 0x00);         // Disable FM transmission
    writeCfgRegister(0x60, 0x80);         // Enable FM transmission, start sending the tone
}
