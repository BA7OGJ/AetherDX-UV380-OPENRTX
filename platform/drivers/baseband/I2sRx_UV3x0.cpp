/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * FM receive PCM capture from the HR_C6000 over I2S3 on the MD-UV380.
 *
 * The AT1846S FM discriminator feeds the HR_C6000, and the C6000 returns the
 * FM receive audio as 8 kHz PCM on I2S3. The STM32 is the I2S slave;
 * DMA1 Stream 0 fills a circular buffer in main SRAM. Only the left channel
 * is used because the C6000 sends the same FM audio on both channels.
 * This pinout, framing and DMA mapping match OpenGD77's MD-UV380 X2 I2S
 * setup and the RadioFoundry board measurements for this hardware family.
 */

#include "drivers/baseband/I2sRx_UV3x0.h"
#include "hwconfig.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <stm32f4xx.h>

static constexpr size_t I2S_HALF_FRAMES = C6000_I2S_RX_BLOCK_SAMPLES;
static constexpr size_t I2S_HALF_HALFWORDS = I2S_HALF_FRAMES * 2U;
static constexpr size_t I2S_DMA_HALFWORDS = I2S_HALF_HALFWORDS * 2U;

/*
 * Philips framing, 32-bit channel frame with 16-bit data, CPOL high, I2S3
 * as slave receiver. Bits mirror DMRVoice_UV3x0.cpp and OpenGD77's
 * MX_I2S3_Init() on the same pins.
 */
static constexpr uint32_t I2S_CFGR_COMMON =
    SPI_I2SCFGR_I2SMOD | SPI_I2SCFGR_CHLEN | SPI_I2SCFGR_CKPOL;
static constexpr uint32_t I2S_MAIN_CFGR = I2S_CFGR_COMMON
                                        | SPI_I2SCFGR_I2SCFG_0;
static constexpr uint32_t I2S_I2SPR = 2U;

/* DMA1 Stream 0, channel 0: SPI3 RX, 16-bit, memory increment, circular. */
static constexpr uint32_t DMA_RX_CR = DMA_SxCR_PL_1 | DMA_SxCR_MSIZE_0
                                    | DMA_SxCR_PSIZE_0 | DMA_SxCR_MINC
                                    | DMA_SxCR_CIRC;
static constexpr uint32_t DMA_RX_FLAGS = DMA_LIFCR_CTCIF0 | DMA_LIFCR_CHTIF0
                                       | DMA_LIFCR_CTEIF0 | DMA_LIFCR_CDMEIF0
                                       | DMA_LIFCR_CFEIF0;

static uint16_t *rxBuffer = nullptr;
static int8_t lastHalf = 0;
static bool started = false;

/**
 * Configure one GPIO pin for its I2S alternate function.
 *
 * @param gpio: GPIO port.
 * @param pin: pin number.
 * @param alternateFunction: alternate function number.
 */
static void configureI2sPin(GPIO_TypeDef *gpio, const uint8_t pin,
                            const uint8_t alternateFunction)
{
    const uint32_t modeShift = static_cast<uint32_t>(pin) * 2U;
    const uint32_t afrShift = (static_cast<uint32_t>(pin) % 8U) * 4U;
    const uint8_t afrIndex = static_cast<uint8_t>(pin / 8U);

    gpio->MODER = (gpio->MODER & ~(3UL << modeShift)) | (2UL << modeShift);
    gpio->AFR[afrIndex] = (gpio->AFR[afrIndex] & ~(0xFUL << afrShift))
                        | (static_cast<uint32_t>(alternateFunction)
                           << afrShift);
}

/**
 * Configure the I2S3 pins shared with the C6000 PCM link.
 *
 * PA15 = I2S3_WS (AF6), PC10 = I2S3_CK (AF6), PC12 = I2S3_SD (AF6).
 * The I2S3ext output pin PC11 is not enabled; the APRS path only receives.
 */
static void configureI2sPins()
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOCEN
                  | RCC_AHB1ENR_DMA1EN;
    RCC->APB1ENR |= RCC_APB1ENR_SPI3EN;
    __DSB();

    configureI2sPin(GPIOA, 15U, 6U);
    configureI2sPin(GPIOC, 10U, 6U);
    configureI2sPin(GPIOC, 12U, 6U);
}

/**
 * Disable I2S3 receive DMA and clear its pending flags.
 */
static void stopHardware()
{
    SPI3->I2SCFGR &= ~SPI_I2SCFGR_I2SE;
    SPI3->CR2 &= ~SPI_CR2_RXDMAEN;
    DMA1_Stream0->CR = 0U;
    DMA1->LIFCR = DMA_RX_FLAGS;
}

int c6000I2sRxStart(void)
{
    if (started != false)
        return 0;

    rxBuffer =
        static_cast<uint16_t *>(malloc(I2S_DMA_HALFWORDS * sizeof(uint16_t)));
    if (rxBuffer == nullptr)
        return -ENOMEM;

    memset(rxBuffer, 0, I2S_DMA_HALFWORDS * sizeof(uint16_t));

    configureI2sPins();
    stopHardware();

    SPI3->I2SPR = I2S_I2SPR;
    SPI3->I2SCFGR = I2S_MAIN_CFGR;

    DMA1_Stream0->PAR = reinterpret_cast<uint32_t>(&SPI3->DR);
    DMA1_Stream0->M0AR = reinterpret_cast<uint32_t>(rxBuffer);
    DMA1_Stream0->NDTR = I2S_DMA_HALFWORDS;
    DMA1_Stream0->FCR = 0U;
    DMA1_Stream0->CR = DMA_RX_CR;
    DMA1_Stream0->CR |= DMA_SxCR_EN;

    SPI3->CR2 |= SPI_CR2_RXDMAEN;
    SPI3->I2SCFGR |= SPI_I2SCFGR_I2SE;

    lastHalf = 0;
    started = true;
    return 0;
}

void c6000I2sRxStop(void)
{
    if (started == false)
        return;

    stopHardware();
    free(rxBuffer);
    rxBuffer = nullptr;
    started = false;
}

int c6000I2sRxRead(int16_t *out, size_t maxSamples)
{
    if ((out == nullptr) || (maxSamples < C6000_I2S_RX_BLOCK_SAMPLES))
        return -EINVAL;

    if (started == false)
        return 0;

    const uint32_t ndtr = DMA1_Stream0->NDTR;
    const int8_t currentHalf = (ndtr > I2S_HALF_HALFWORDS) ? 0 : 1;

    if (currentHalf == lastHalf)
        return 0;

    const int8_t completedHalf = lastHalf;
    lastHalf = currentHalf;

    __DMB();

    const uint16_t *source =
        rxBuffer + (static_cast<size_t>(completedHalf) * I2S_HALF_HALFWORDS);

    for (size_t i = 0U; i < I2S_HALF_FRAMES; i++)
        out[i] = static_cast<int16_t>(source[2U * i]);

    return static_cast<int>(I2S_HALF_FRAMES);
}
