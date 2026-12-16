/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "rtx/OpMode_FM.hpp"
#include "rtx/rtx.h"
#include "core/utils.h"

#ifdef CONFIG_APRS
#include "protocols/APRS/Ax25Frame.hpp"
#include "protocols/APRS/AprsBeacon.hpp"
#include "protocols/APRS/AprsRx.hpp"
#include "protocols/APRS/aprs_rx_store.h"
#ifdef CONFIG_APRS_KISS
#include "protocols/APRS/kiss_tnc.h"
#endif
#ifdef CONFIG_APRS_RX_I2S
#include "drivers/baseband/I2sRx_UV3x0.h"
#endif
#include "core/aprs_debug.h"
#include "drivers/tones/toneGenerator_MDx.h"
#include "core/state.h"
#include "core/gps.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pthread.h>

#ifndef CONFIG_APRS_SSID
#define CONFIG_APRS_SSID 0
#endif

#ifndef CONFIG_APRS_STATUS_TEXT
#define CONFIG_APRS_STATUS_TEXT "OpenRTX APRS test"
#endif

/*
 * Fallback source callsign, used while the user interface has no page to edit
 * the callsign setting: with CONFIG_M17 disabled the M17 settings page, which
 * used to host it, is not compiled in.
 */
#ifndef CONFIG_APRS_CALLSIGN
#define CONFIG_APRS_CALLSIGN "N0CALL"
#endif

/* Number of 30 ms update steps used to key the transmitter before the data. */
static constexpr uint8_t BEACON_TXDELAY_STEPS = 7;

/* Number of 30 ms update steps used as tail time after the last bit. */
static constexpr uint8_t BEACON_TAIL_STEPS = 4;

/* Number of opening flags, acting as the transmitter delay. */
static constexpr uint8_t BEACON_PREAMBLE_FLAGS = 64;

/*
 * Hard limit on the time spent modulating, in 30 ms update steps. A beacon
 * lasts well under a second, so this only triggers if the modulator stops
 * reporting progress: the transmitter must never stay keyed.
 */
static constexpr uint16_t BEACON_MAX_STEPS = 100;

/* Frame and bit stream are kept out of the thread stack. */
static aprs::Ax25Frame beaconFrame;
static constexpr size_t BEACON_BITS_SIZE =
    ((aprs::Ax25Frame::MAX_BITS + 7U) / 8U) + BEACON_PREAMBLE_FLAGS + 2U;
static uint8_t beaconBits[BEACON_BITS_SIZE];
static size_t  beaconLength = 0;
#ifdef CONFIG_APRS_KISS
static uint8_t kissTxFrame[APRS_KISS_MAX_FRAME];
#endif

/* APRS receiver sampling: two 30 ms blocks in double-buffered mode. */
static constexpr uint32_t APRS_RX_SAMPLE_RATE = 9600;
static constexpr size_t APRS_RX_BLOCK_SAMPLES = 288;

/*
 * The ADC DMA writes into this buffer, so it must live in the DMA-capable
 * main SRAM. The small RAM holding .bss is the STM32F405 CCM, which DMA
 * cannot reach. It is allocated on the heap while the stream is open.
 */
static stream_sample_t *aprsRxBuffer = nullptr;

#ifdef CONFIG_APRS_RX_I2S
/* FM receive audio from the C6000 I2S port is 8 kHz; APRS decoding needs 9.6 kHz. */
static constexpr uint32_t APRS_RX_I2S_POLL_MS = 2U;
static constexpr size_t APRS_I2S_INPUT_SAMPLES = C6000_I2S_RX_BLOCK_SAMPLES;
static constexpr size_t APRS_I2S_OUTPUT_SAMPLES =
    (APRS_I2S_INPUT_SAMPLES * 6U) / 5U;
static int16_t aprsI2sInput[APRS_I2S_INPUT_SAMPLES];
static int16_t aprsI2sOutput[APRS_I2S_OUTPUT_SAMPLES];
#endif

/*
 * The audio input stream is intentionally owned by a dedicated low-priority
 * thread: inputStream_getData() waits for the DMA half-buffer and must never
 * block the rtx thread, which also has to service PTT and the squelch.
 */
static constexpr uint32_t APRS_RX_THREAD_STACK = 4096;
static constexpr uint32_t APRS_RX_IDLE_MS = 10;
static std::atomic<bool> aprsRxWant(false);
static std::atomic<bool> aprsRxThreadStarted(false);
static pthread_t aprsRxThread;
static streamId aprsRxWorkerStream = -1;
static pathId aprsRxWorkerPath = -1;
static aprs::AprsRx aprsRxReceiver;

#ifdef CONFIG_APRS_DEBUG
/**
 * Compute the integer square root.
 *
 * @param value: value to process.
 * @return floor(sqrt(value)).
 */
static uint32_t isqrt(uint32_t value)
{
    uint32_t result = 0;
    uint32_t bit = 1u << 30;

    while (bit > value)
        bit >>= 2;

    while (bit != 0)
    {
        if (value >= (result + bit))
        {
            value -= result + bit;
            result = (result >> 1) + bit;
        }
        else
        {
            result >>= 1;
        }

        bit >>= 2;
    }

    return result;
}
#endif

/**
 * Publish the worker request flag to the APRS debug interface.
 *
 * @param want: true while the receiver should be active.
 */
static void aprsRxPublishWant(const bool want)
{
#ifdef CONFIG_APRS_DEBUG
    aprsDebugPublishRxWant(want);
#else
    (void) want;
#endif
}

/**
 * Publish the worker thread state to the APRS debug interface.
 *
 * @param started: true once the worker thread exists.
 */
static void aprsRxPublishStarted(const bool started)
{
#ifdef CONFIG_APRS_DEBUG
    aprsDebugPublishRxThread(started);
#else
    (void) started;
#endif
}

/**
 * Publish the worker audio stream and path state to the debug interface.
 */
static void aprsRxPublishStream()
{
#ifdef CONFIG_APRS_DEBUG
    int32_t pathStatus = -1;

    if (aprsRxWorkerPath > 0)
        pathStatus = static_cast<int32_t>(
            audioPath_getStatus(aprsRxWorkerPath));

    aprsDebugPublishRxStream(static_cast<int32_t>(aprsRxWorkerStream),
                             static_cast<int32_t>(aprsRxWorkerPath),
                             pathStatus);
#endif
}

/** Record an APRS receive audio open failure. */
static void aprsRxPublishOpenError()
{
#ifdef CONFIG_APRS_DEBUG
    aprsDebugPublishRxOpenError();
#endif
}

#ifndef CONFIG_APRS_RX_I2S
/** Record an APRS receive audio read failure. */
static void aprsRxPublishReadError()
{
#ifdef CONFIG_APRS_DEBUG
    aprsDebugPublishRxReadError();
#endif
}
#endif

/**
 * Publish statistics of one received audio block.
 *
 * @param block: received baseband audio block.
 */
static void aprsRxPublishBlock(const dataBlock_t &block)
{
#ifdef CONFIG_APRS_DEBUG
    int32_t min = 0;
    int32_t max = 0;
    uint32_t rms = 0;
    uint64_t sumSquares = 0;
    const size_t count = block.len;

    if ((block.data != nullptr) && (count > 0))
    {
        min = block.data[0];
        max = block.data[0];

        for (size_t i = 0; i < count; i++)
        {
            const int32_t sample = block.data[i];

            if (sample < min)
                min = sample;
            if (sample > max)
                max = sample;

            sumSquares += static_cast<uint64_t>(
                static_cast<uint32_t>(sample * sample));
        }

        rms = isqrt(static_cast<uint32_t>(sumSquares / count));
    }

    aprsDebugPublishRxBlock(static_cast<uint32_t>(count),
                            static_cast<int16_t>(min),
                            static_cast<int16_t>(max),
                            static_cast<int16_t>(rms),
                            aprsRxReceiver.carrierDetected());
#else
    (void) block;
#endif
}

/** Record one decoded APRS packet. */
static void aprsRxPublishPacket()
{
#ifdef CONFIG_APRS_DEBUG
    aprsDebugPublishRxPacket();
#endif
}

/**
 * Store a decoded APRS packet for the user interface.
 *
 * @param packet: decoded packet.
 */
static void storeAprsPacket(const aprs::AprsPacket &packet)
{
    struct aprsRxRecord record;

    memset(&record, 0, sizeof(record));

    if (packet.sourceSsid == 0)
    {
        snprintf(record.source, sizeof(record.source), "%s", packet.source);
    }
    else
    {
        snprintf(record.source, sizeof(record.source), "%s-%u",
                 packet.source, packet.sourceSsid);
    }

    strncpy(record.info, packet.info, sizeof(record.info) - 1);
    record.hasPosition = packet.position;
    record.latitude = packet.latitude;
    record.longitude = packet.longitude;
    aprsRxStorePush(&record);
}

/**
 * Close the APRS audio input and reset the decoder.
 *
 * Only the APRS receive worker calls this function.
 */
static void aprsRxWorkerClose()
{
    const bool wasOpen = (aprsRxWorkerStream >= 0) ||
                         (aprsRxWorkerPath > 0);

#ifdef CONFIG_APRS_RX_I2S
    c6000I2sRxStop();
#endif

    if (aprsRxWorkerStream >= 0)
    {
        audioStream_terminate(aprsRxWorkerStream);
        aprsRxWorkerStream = -1;
    }

    if (aprsRxWorkerPath > 0)
    {
        audioPath_release(aprsRxWorkerPath);
        aprsRxWorkerPath = -1;
    }

    if (aprsRxBuffer != nullptr)
    {
        std::free(aprsRxBuffer);
        aprsRxBuffer = nullptr;
    }

    if (wasOpen)
    {
        aprsRxReceiver.reset();
        aprsRxPublishStream();
    }
}

#ifdef CONFIG_APRS_RX_I2S
/**
 * Resample 8 kHz mono PCM to 9.6 kHz with linear interpolation.
 *
 * Each call processes a block of 5 input samples into 6 output samples. The
 * final interpolated sample of a block repeats the last input sample because
 * the next block's first sample is not available yet; the resulting timing
 * error is one sixth of a sample per block.
 *
 * @param in: input samples.
 * @param inLen: number of input samples.
 * @param out: destination for resampled samples.
 * @param maxOut: destination capacity.
 * @return number of samples written, zero if the destination is too small.
 */
static size_t aprsResample8kTo9k6(const int16_t *in, const size_t inLen,
                                  int16_t *out, const size_t maxOut)
{
    if (inLen == 0U)
        return 0U;

    const size_t outLen = (inLen * 6U) / 5U;
    if (outLen > maxOut)
        return 0U;

    for (size_t k = 0U; k < outLen; k++)
    {
        const size_t scaled = k * 5U;
        const size_t idx = scaled / 6U;
        const size_t frac = scaled % 6U;
        const int32_t a = in[idx];
        const int32_t b = ((idx + 1U) < inLen) ? in[idx + 1U] : a;
        const int32_t weighted =
            (a * static_cast<int32_t>(6U - frac))
            + (b * static_cast<int32_t>(frac));

        out[k] = static_cast<int16_t>(weighted / 6);
    }

    return outLen;
}
#endif

/**
 * APRS receive worker.
 *
 * It owns the audio input stream and may block waiting for samples. The rtx
 * thread only publishes aprsRxWant and is never blocked by the DMA sync.
 */
static void *aprsRxWorkerEntry(void *arg)
{
    (void) arg;

    while (true)
    {
        if (aprsRxWant.load(std::memory_order_acquire) == false)
        {
            aprsRxWorkerClose();
            sleepFor(0, APRS_RX_IDLE_MS);
            continue;
        }

#ifdef CONFIG_APRS_RX_I2S
        if (aprsRxWorkerPath <= 0)
        {
            aprsRxWorkerPath = audioPath_request(SOURCE_RTX, SINK_MCU,
                                                  PRIO_RX);
            if (aprsRxWorkerPath <= 0)
            {
                aprsRxWorkerPath = -1;
                aprsRxPublishOpenError();
                aprsRxPublishStream();
                sleepFor(0, APRS_RX_IDLE_MS);
                continue;
            }

            if (c6000I2sRxStart() < 0)
            {
                audioPath_release(aprsRxWorkerPath);
                aprsRxWorkerPath = -1;
                aprsRxPublishOpenError();
                aprsRxPublishStream();
                sleepFor(0, APRS_RX_IDLE_MS);
                continue;
            }

            aprsRxReceiver.reset();
            aprsRxPublishStream();
        }

        const int inputSamples =
            c6000I2sRxRead(aprsI2sInput, APRS_I2S_INPUT_SAMPLES);
        if (inputSamples <= 0)
        {
            sleepFor(0, APRS_RX_I2S_POLL_MS);
            continue;
        }


        /* TX or disabling may have arrived while waiting for the block. */
        if (aprsRxWant.load(std::memory_order_acquire) == false)
            continue;

        const size_t outputSamples = aprsResample8kTo9k6(
            aprsI2sInput, static_cast<size_t>(inputSamples), aprsI2sOutput,
            APRS_I2S_OUTPUT_SAMPLES);
        if (outputSamples == 0U)
            continue;

        aprsRxReceiver.update(aprsI2sOutput, outputSamples);

        dataBlock_t block;
        block.data = aprsI2sOutput;
        block.len = outputSamples;
        aprsRxPublishBlock(block);
#else
        if (aprsRxWorkerStream < 0)
        {
            aprsRxWorkerPath = audioPath_request(SOURCE_RTX, SINK_MCU,
                                                  PRIO_RX);
            if (aprsRxWorkerPath <= 0)
            {
                aprsRxWorkerPath = -1;
                aprsRxPublishOpenError();
                aprsRxPublishStream();
                sleepFor(0, APRS_RX_IDLE_MS);
                continue;
            }

            const size_t bufferSamples = 2U * APRS_RX_BLOCK_SAMPLES;
            aprsRxBuffer = static_cast<stream_sample_t *>(
                std::malloc(bufferSamples * sizeof(stream_sample_t)));
            if (aprsRxBuffer == nullptr)
            {
                audioPath_release(aprsRxWorkerPath);
                aprsRxWorkerPath = -1;
                aprsRxPublishOpenError();
                aprsRxPublishStream();
                sleepFor(0, APRS_RX_IDLE_MS);
                continue;
            }

            aprsRxWorkerStream = audioStream_start(
                aprsRxWorkerPath, aprsRxBuffer, bufferSamples,
                APRS_RX_SAMPLE_RATE, STREAM_INPUT | BUF_CIRC_DOUBLE);
            if (aprsRxWorkerStream < 0)
            {
                audioPath_release(aprsRxWorkerPath);
                aprsRxWorkerPath = -1;
                aprsRxWorkerStream = -1;
                std::free(aprsRxBuffer);
                aprsRxBuffer = nullptr;
                aprsRxPublishOpenError();
                aprsRxPublishStream();
                sleepFor(0, APRS_RX_IDLE_MS);
                continue;
            }

            aprsRxReceiver.reset();
            aprsRxPublishStream();
        }

        dataBlock_t block = inputStream_getData(aprsRxWorkerStream);

        /* TX or disabling may have arrived while waiting for the block. */
        if (aprsRxWant.load(std::memory_order_acquire) == false)
            continue;

        if (block.data == nullptr)
        {
            aprsRxPublishReadError();
            aprsRxWorkerClose();
            sleepFor(0, APRS_RX_IDLE_MS);
            continue;
        }

        aprsRxReceiver.update(block);
        aprsRxPublishBlock(block);
#endif

        aprs::AprsPacket packet;
        while (aprsRxReceiver.getPacket(packet))
        {
            storeAprsPacket(packet);
            aprsRxPublishPacket();
        }
    }

    return nullptr;
}

#ifdef CONFIG_APRS_KISS
/**
 * Forward every valid HDLC frame to the KISS port.
 *
 * The frame excludes its two-byte frame check sequence. The KISS bridge
 * ignores frames while the port is inactive.
 *
 * @param frame: AX.25 frame bytes.
 * @param len: number of frame bytes.
 */
static void aprsRxForwardKissFrame(const uint8_t *frame, const size_t len)
{
    (void) aprsKissPushRxFrame(frame, len);
}
#endif

/**
 * Start the APRS receive worker once, on the first FM enable.
 */
static void aprsRxWorkerStart()
{
    if (aprsRxThreadStarted.load(std::memory_order_acquire))
        return;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, APRS_RX_THREAD_STACK);

#ifdef CONFIG_APRS_KISS
    aprsRxReceiver.setFrameCallback(aprsRxForwardKissFrame);
#endif

    if (pthread_create(&aprsRxThread, &attr, aprsRxWorkerEntry, nullptr) == 0)
    {
        aprsRxThreadStarted.store(true, std::memory_order_release);
        aprsRxPublishStarted(true);
    }

    pthread_attr_destroy(&attr);
}
#endif

#if defined(PLATFORM_TTWRPLUS)
#include "drivers/baseband/AT1846S.h"
#endif

/**
 * \internal
 * On MD-UV3x0 radios the volume knob does not regulate the amplitude of the
 * analog signal towards the audio amplifier but it rather serves to provide a
 * digital value to be fed into the HR_C6000 lineout DAC gain. We thus have to
 * provide the helper function below to keep the real volume level consistent
 * with the knob position.
 */
#if defined(PLATFORM_TTWRPLUS)
void _setVolume()
{
    static uint8_t oldVolume = 0xFF;
    uint8_t volume = platform_getVolumeLevel();

    if(volume == oldVolume)
        return;

    // AT1846S volume control is 4 bit
    AT1846S::instance().setRxAudioGain(volume / 16, volume / 16);
    oldVolume = volume;
}
#endif

OpMode_FM::OpMode_FM() : rfSqlOpen(false), sqlOpen(false), enterRx(true),
                         beaconState(BEACON_IDLE), beaconTimer(0), beaconSteps(0),
                         beaconAutoTicks(0)
{
}

OpMode_FM::~OpMode_FM()
{
}

void OpMode_FM::enable()
{
    // When starting, close squelch and prepare for entering in RX mode.
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = true;

    #ifdef CONFIG_APRS
    // Never carry a beacon across an operating mode change.
    toneGen_afskStop();
    beaconState = BEACON_IDLE;
    beaconAutoTicks = 0;
    aprsRxWant.store(false, std::memory_order_release);
    aprsRxPublishWant(false);
    aprsRxWorkerStart();
    #endif
}

void OpMode_FM::disable()
{
    // Clean shutdown.
    platform_ledOff(GREEN);
    platform_ledOff(RED);

    #ifdef CONFIG_APRS
    toneGen_afskStop();
    beaconState = BEACON_IDLE;
    beaconAutoTicks = 0;
    aprsRxWant.store(false, std::memory_order_release);
    aprsRxPublishWant(false);
    #endif

    audioPath_release(rxAudioPath);
    audioPath_release(txAudioPath);
    radio_disableRtx();
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = false;
}

#ifdef CONFIG_APRS
void OpMode_FM::updateBeacon(rtxStatus_t *const status)
{
    /*
     * Abort a beacon in progress if the user grabs the PTT or if the channel
     * is locked out. Note that pttDisable is deliberately not checked here: it
     * also carries the user interface screen guard, which exists to stop a
     * stray PTT press from transmitting while browsing menus. A beacon is an
     * explicit action, and it is started from the very screens that guard
     * covers, so only the hard lockout applies.
     */
    if((beaconState != BEACON_IDLE) &&
       (platform_getPttStatus() || (status->txDisable != 0)))
    {
        toneGen_afskStop();
        radio_disableRtx();
        status->txLineIn = 0;

        status->opStatus = OFF;
        enterRx = true;
        sqlOpen = false;
        beaconState = BEACON_IDLE;
        return;
    }

    switch(beaconState)
    {
        case BEACON_IDLE:
        {
            bool beaconRequested = aprs::takeBeaconRequest();
            bool kissRequested = false;
            #ifdef CONFIG_APRS_KISS
            size_t kissLength = 0;

            /*
             * Only dequeue a host frame when the transmitter is free, so
             * KISS frames wait during user PTT or hardware lockout.
             */
            if((beaconRequested == false) && (status->txDisable == 0) &&
               (status->opStatus != TX))
            {
                kissRequested = aprsKissPopTxFrame(kissTxFrame, &kissLength);
            }
            #endif

            if((beaconRequested == false) && (kissRequested == false))
            {
                /*
                 * Periodic beacon: the interval is stored as an index into
                 * the minute table, zero meaning manual transmission only.
                 * The timer only advances while the radio is in RX, so it
                 * never keys the transmitter while the mode is shutting down.
                 */
                uint8_t intervalIdx = state.settings.aprsBeaconInterval;
                if (intervalIdx >= APRS_BEACON_INTERVAL_COUNT)
                    intervalIdx = 0;

                const uint32_t interval =
                    aprs_beacon_intervals[intervalIdx];

                if ((interval > 0) && (status->opStatus == RX) &&
                    (status->txDisable == 0))
                {
                    beaconAutoTicks++;
                    if (beaconAutoTicks >= (interval * 2000UL))
                    {
                        beaconAutoTicks = 0;
                        aprs::requestBeacon();
                    }
                }
                else
                {
                    beaconAutoTicks = 0;
                }
                return;
            }

            beaconAutoTicks = 0;

            /*
             * Respect the hard lockout and never take the transmitter away
             * from a user holding the PTT. The user interface screen guard in
             * pttDisable does not apply: see the note at the top of this
             * function.
             */
            if((status->txDisable != 0) || (status->opStatus == TX))
            {
                return;
            }

            #ifdef CONFIG_APRS_KISS
            if(kissRequested)
            {
                beaconLength = aprs::ax25EncodeFrame(
                    kissTxFrame, kissLength, beaconBits, sizeof(beaconBits),
                    BEACON_PREAMBLE_FLAGS);

                if(beaconLength == 0)
                    return;

                audioPath_release(rxAudioPath);
                radio_disableRtx();
                status->txLineIn = 1;
                radio_enableTx();

                status->opStatus = TX;
                beaconTimer = BEACON_TXDELAY_STEPS;
                beaconSteps = 0;
                beaconState = BEACON_TXDELAY;
                break;
            }
            #endif

            const char *callsign = status->source_address;

            if((callsign[0] == '\0') || (strcmp(callsign, "N0CALL") == 0))
                callsign = CONFIG_APRS_CALLSIGN;

            const uint8_t ssid = state.settings.aprsSsid & 0x0F;

            uint8_t path = state.settings.aprsPath;
            if (path >= APRS_PATH_COUNT)
                path = APRS_PATH_WIDE1_1;

            const char *comment = state.settings.aprsComment;
            if (comment[0] == '\0')
                comment = CONFIG_APRS_STATUS_TEXT;

            bool beaconBuilt = false;

            #ifdef CONFIG_GPS
            /*
             * With a valid GPS fix send a position report, otherwise fall
             * back to a status report. Read only access to state is safe
             * without the mutex, as in the M17 mode handler.
             */
            if((state.gpsDetected != false) &&
               (state.settings.gps_enabled != 0) &&
               (state.gps_data.fix_quality != FIX_QUALITY_NO_FIX) &&
               (state.gps_data.fix_quality != FIX_QUALITY_ESTIMATED))
            {
                beaconBuilt = aprs::buildPositionBeacon(
                                  beaconFrame, callsign, ssid,
                                  state.gps_data.latitude,
                                  state.gps_data.longitude,
                                  comment, path);
            }
            #endif

            if(beaconBuilt == false)
            {
                beaconBuilt = aprs::buildStatusBeacon(
                                  beaconFrame, callsign, ssid, comment, path);
            }

            if(beaconBuilt == false)
            {
                return;
            }
            beaconLength = beaconFrame.encode(beaconBits, sizeof(beaconBits),
                                              BEACON_PREAMBLE_FLAGS);

            if(beaconLength == 0)
                return;

            /* The modulator feeds the baseband chip from the MCU line input. */
            audioPath_release(rxAudioPath);
            radio_disableRtx();
            status->txLineIn = 1;
            radio_enableTx();

            status->opStatus = TX;
            beaconTimer = BEACON_TXDELAY_STEPS;
            beaconSteps = 0;
            beaconState = BEACON_TXDELAY;
            break;
        }

        case BEACON_TXDELAY:
            if(beaconTimer > 0)
            {
                beaconTimer--;
                return;
            }

            toneGen_afskStart(beaconBits, beaconLength * 8);

            if(toneGen_afskBusy() == false)
            {
                /* Modulator refused to start: give the transmitter back. */
                radio_disableRtx();
                status->txLineIn = 0;
                status->opStatus = OFF;
                enterRx = true;
                beaconState = BEACON_IDLE;
                return;
            }

            beaconState = BEACON_SENDING;
            break;

        case BEACON_SENDING:
            beaconSteps++;

            /*
             * Never leave the transmitter keyed: if the modulator stops
             * reporting progress, or takes far longer than a beacon can, shut
             * the transmission down.
             */
            if((toneGen_afskBusy() == false) || (beaconSteps > BEACON_MAX_STEPS))
            {
                toneGen_afskStop();
                beaconTimer = BEACON_TAIL_STEPS;
                beaconState = BEACON_TAIL;
            }
            break;

        case BEACON_TAIL:
            if(beaconTimer > 0)
            {
                beaconTimer--;
                return;
            }

            toneGen_afskStop();
            radio_disableRtx();
            status->txLineIn = 0;

            status->opStatus = OFF;
            enterRx = true;
            sqlOpen = false;
            beaconState = BEACON_IDLE;
            break;
    }
}
#endif

#ifdef CONFIG_APRS
void OpMode_FM::updateAprsRx(rtxStatus_t *const status)
{
#ifdef CONFIG_APRS_KISS
    const bool want = (status->opStatus == RX) &&
                      ((state.settings.aprsRxEnabled != 0) ||
                       (state.settings.aprsKissEnabled != 0));
#else
    const bool want = (status->opStatus == RX) &&
                      (state.settings.aprsRxEnabled != 0);
#endif

    aprsRxWant.store(want, std::memory_order_release);
    aprsRxPublishWant(want);

    if (want)
        aprsRxWorkerStart();
}
#endif

void OpMode_FM::update(rtxStatus_t *const status, const bool newCfg)
{
    (void) newCfg;

    /*
     * Advance the beacon state machine first: the PTT logic below must see the
     * state the beacon may have just entered, otherwise the "PTT released"
     * branch would immediately shut down a transmission the beacon started.
     */
    #ifdef CONFIG_APRS
    updateBeacon(status);
    const bool beaconActive = (beaconState != BEACON_IDLE);
    #else
    const bool beaconActive = false;
    #endif

    #if defined(PLATFORM_TTWRPLUS)
    // Set output volume by changing the HR_C6000 DAC gain
    _setVolume();
    #endif

    // RX logic
    if(status->opStatus == RX)
    {
        // RF squelch mechanism: the squelch level is the S-level opening
        // it, S0 (open) to S9 + 20 dB, as on the S-meter
        rssi_t squelch = sLevelToRssi(status->sqlLevel);
        rssi_t rssi    = rtx_getRssi();

        // Provide a bit of hysteresis, only change state if the RSSI has
        // moved more than 1dBm on either side of the current squelch setting.
        if((rfSqlOpen == false) && (rssi > (squelch + 1))) rfSqlOpen = true;
        if((rfSqlOpen == true)  && (rssi < (squelch - 1))) rfSqlOpen = false;

        // Local flags for current RF and tone squelch status
        bool rfSql   = ((status->rxToneEn == 0) && (rfSqlOpen == true));
        bool toneSql = ((status->rxToneEn == 1) && radio_checkRxDigitalSquelch());

        // Audio control
        if((sqlOpen == false) && (rfSql || toneSql))
        {
            rxAudioPath = audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX);
            if(rxAudioPath > 0) sqlOpen = true;
        }

        if((sqlOpen == true) && (rfSql == false) && (toneSql == false))
        {
            audioPath_release(rxAudioPath);
            sqlOpen = false;
        }
    }
    else if((status->opStatus == OFF) && enterRx)
    {
        radio_disableRtx();

        radio_enableRx();
        status->opStatus = RX;
        enterRx = false;
    }

    // TX logic
    if(beaconActive == false && platform_getPttStatus() &&
       (status->opStatus != TX) && (status->pttDisable == 0))
    {
        audioPath_release(rxAudioPath);
        radio_disableRtx();

        txAudioPath = audioPath_request(SOURCE_MIC, SINK_RTX, PRIO_TX);
        radio_enableTx();

        status->opStatus = TX;
    }

    if(beaconActive == false && !platform_getPttStatus() &&
       (status->opStatus == TX))
    {
        audioPath_release(txAudioPath);
        radio_disableRtx();

        status->opStatus = OFF;
        enterRx = true;
        sqlOpen = false;  // Force squelch to be redetected.
    }

    #ifdef CONFIG_APRS
    // Decode APRS packets from the receiver audio while in RX.
    updateAprsRx(status);
    #endif

    // Led control logic
    switch(status->opStatus)
    {
        case RX:
            if(radio_checkRxDigitalSquelch())
            {
                platform_ledOn(GREEN);  // Red + green LEDs ("orange"): tone squelch open
                platform_ledOn(RED);
            }
            else if(rfSqlOpen)
            {
                platform_ledOn(GREEN);  // Green LED only: RF squelch open
                platform_ledOff(RED);
            }
            else
            {
                platform_ledOff(GREEN);
                platform_ledOff(RED);
            }

            break;

        case TX:
            platform_ledOff(GREEN);
            platform_ledOn(RED);
            break;

        default:
            platform_ledOff(GREEN);
            platform_ledOff(RED);
            break;
    }

    // Sleep thread for 30ms for 33Hz update rate. APRS sampling is performed
    // by its own thread, so the rtx thread never waits for the DMA buffer.
    sleepFor(0u, 30u);
}

bool OpMode_FM::rxSquelchOpen()
{
    return sqlOpen;
}
