/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * SPDX-FileCopyrightText: Copyright (C) 2019 Kai Ludwig, DG4KLU
 * SPDX-FileCopyrightText: Copyright (C) 2020-2025 Roger Clark, VK3KYY / G4KYF
 * SPDX-FileCopyrightText: Copyright (C) 2020-2025 Daniel Caujolle-Bert, F1RMB
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Receive-only DMR engine for the HR-C6000 on MD-UV3x0.
 *
 * The timeslot state machine, LC handling and interrupt layout are adapted
 * from the OpenGD77 MD-UV380 firmware:
 *   application/source/hardware/HR-C6000.c
 *     HRC6000InitDigitalDmrRx(), hrc6000TimeslotInterruptHandler(),
 *     hrc6000SysInterruptHandler(), hrc6000SysReceivedDataInt(),
 *     hrc6000HandleLCData()
 *   Core/Src/main.c and Core/Src/stm32f4xx_it.c (EXTI0/1/2 pin setup)
 * Reuse is with permission of the OpenGD77 maintainer. The original OpenGD77
 * notice is preserved below.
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

#include "interfaces/dmr.h"
#include "interfaces/delays.h"
#include "peripherals/gpio.h"
#include "protocols/DMR/DMRLC.h"
#include "protocols/DMR/dmrDefines.h"
#include "core/threads.h"
#include "drivers/baseband/HR_C6000.h"
#include "hwconfig.h"
#include <atomic>
#include <errno.h>
#include <miosix.h>
#include <pthread.h>
#include <string.h>

constexpr uint32_t ALL_CALL_ID = 0xFFFFFFU;

constexpr uint8_t LC_GROUP_FLAG   = 0x00U;
constexpr uint8_t LC_PRIVATE_FLAG = 0x03U;

constexpr uint8_t SYNC_CLASS_DATA = 0x02U;

constexpr uint8_t REG41_RX_NEXT   = 0x50U; ///< Receive during next timeslot.
constexpr uint8_t REG41_IDLE_NEXT = 0x00U; ///< No RX/TX during next timeslot.
constexpr uint8_t REG40_DMR_RX    = 0xC3U; ///< DMR RX enable, passive timing.

constexpr uint8_t TS_STABLE_THRESHOLD  = 4U;
constexpr uint8_t TS_DISAGREE_THRESHOLD = 3U;
constexpr uint8_t TS_IS_LOCKED         = 6U;
constexpr uint32_t TS_END_TICK_TIMEOUT = 13U; ///< 13 timeslots, about 390 ms.
constexpr uint32_t TS_IDLE_TICK_TIMEOUT = 20U; ///< 20 timeslots, about 600 ms.

/*
 * A call that stops receiving CRC-valid frames is considered ended after
 * 2 seconds. This matches the order of magnitude of the OpenGD77 QSO data
 * timer while still tolerating several lost DMR bursts.
 */
constexpr uint32_t CALL_INACTIVITY_TIMEOUT_MS = 2000U;

/*
 * "Recently valid frame" hold time used by the synced flag, so that a brief
 * timeslot disagreement does not immediately clear synchronization.
 */
constexpr uint32_t SYNC_HOLD_MS = 1000U;

constexpr size_t DMR_WORKER_STACK_SIZE = 3072U;
constexpr uint8_t EXTI_PRIORITY = 5U;

constexpr uint32_t C6000_EXTI_MASK = EXTI_IMR_MR0 | EXTI_IMR_MR1 | EXTI_IMR_MR2;

constexpr uint32_t EVENT_TS    = 1U << 0;
constexpr uint32_t EVENT_SYS   = 1U << 1;
constexpr uint32_t EVENT_RF_TX = 1U << 2;

enum class SlotState : uint8_t
{
    IDLE   = 0, ///< Waiting for a valid frame to start reception.
    RX_1   = 1, ///< Receive/track/arm next slot.
    RX_2   = 2, ///< Arm the following receive slot.
    RX_END = 3  ///< Terminator received, re-arm on the next timeslot.
};

struct DmrEngineState
{
    dmrEngineStatus status;
    dmrEngineConfig config;
    pthread_mutex_t statusMutex;
    pthread_mutex_t serviceMutex;
    pthread_mutex_t stateMutex;
    pthread_cond_t stateCond;
    pthread_t workerThread;
    std::atomic<uint32_t> irqEvents;
    std::atomic<uint32_t> tsIrqTick;
    std::atomic<uint32_t> sysIrqTick;
    std::atomic<uint32_t> rfTxIrqTick;

    /* Worker-only state, guarded by serviceMutex. */
    SlotState slotState;
    uint32_t tickCount;
    uint32_t lastActivityTickMs;
    uint32_t lastValidFrameTickMs;
    int startResult;
    int timeCode;
    int tsAgreed;
    int tsDisagreed;
    int tsLockedTS;
    bool workerCreated;
    bool startPending;
    bool startComplete;
    bool running;
    bool recentValidFrame;
    bool haveCach;
    uint8_t lastCachColorCode;
    uint8_t lastCachTimeSlot;

    DmrEngineState() :
        status{}, config{}, workerThread{}, irqEvents(0), tsIrqTick(0),
        sysIrqTick(0), rfTxIrqTick(0), slotState(SlotState::IDLE),
        tickCount(0), lastActivityTickMs(0), lastValidFrameTickMs(0),
        startResult(0), timeCode(-1), tsAgreed(0), tsDisagreed(0),
        tsLockedTS(-1), workerCreated(false), startPending(false),
        startComplete(false), running(false), recentValidFrame(false),
        haveCach(false), lastCachColorCode(0), lastCachTimeSlot(0)
    {
        memset(&status, 0, sizeof(status));
        memset(&config, 0, sizeof(config));

        pthread_mutex_init(&statusMutex, nullptr);
        pthread_mutex_init(&serviceMutex, nullptr);
        pthread_mutex_init(&stateMutex, nullptr);
        pthread_cond_init(&stateCond, nullptr);
    }
};

static DmrEngineState engine;

static inline uint32_t tickNow()
{
    return static_cast<uint32_t>(getTick());
}

static void disableExti()
{
    miosix::FastInterruptDisableLock lock;

    NVIC_DisableIRQ(EXTI0_IRQn);
    NVIC_DisableIRQ(EXTI1_IRQn);
    NVIC_DisableIRQ(EXTI2_IRQn);
    EXTI->IMR &= ~C6000_EXTI_MASK;
    EXTI->PR = C6000_EXTI_MASK;
    NVIC_ClearPendingIRQ(EXTI0_IRQn);
    NVIC_ClearPendingIRQ(EXTI1_IRQn);
    NVIC_ClearPendingIRQ(EXTI2_IRQn);
    engine.irqEvents.store(0, std::memory_order_relaxed);
}

static void configureExti()
{
    /*
     * PC0 is the C6000 timeslot interrupt, PC1 the system interrupt and PC2
     * the RF TX interrupt. OpenGD77 configures them as falling-edge EXTI
     * inputs (Core/Src/main.c, TIME_SLOT_INTER_Pin/SYS_INTER_Pin/
     * RF_TX_INTER_Pin). Only EXTICR[0] and lines 0..2 are touched, so the
     * channel selector's EXTI11/14 configuration is left alone.
     */
    gpio_setMode(C6000_TS, INPUT);
    gpio_setMode(C6000_SYS, INPUT);
    gpio_setMode(C6000_RF_TX, INPUT);

    SYSCFG->EXTICR[0] &= ~(SYSCFG_EXTICR1_EXTI0 | SYSCFG_EXTICR1_EXTI1 |
                           SYSCFG_EXTICR1_EXTI2);
    SYSCFG->EXTICR[0] |= SYSCFG_EXTICR1_EXTI0_PC | SYSCFG_EXTICR1_EXTI1_PC |
                         SYSCFG_EXTICR1_EXTI2_PC;

    EXTI->RTSR &= ~C6000_EXTI_MASK;
    EXTI->FTSR |= C6000_EXTI_MASK;
    EXTI->PR = C6000_EXTI_MASK;

    NVIC_SetPriority(EXTI0_IRQn, EXTI_PRIORITY);
    NVIC_SetPriority(EXTI1_IRQn, EXTI_PRIORITY);
    NVIC_SetPriority(EXTI2_IRQn, EXTI_PRIORITY);
}

static void enableExti()
{
    miosix::FastInterruptDisableLock lock;

    EXTI->PR = C6000_EXTI_MASK;
    NVIC_ClearPendingIRQ(EXTI0_IRQn);
    NVIC_ClearPendingIRQ(EXTI1_IRQn);
    NVIC_ClearPendingIRQ(EXTI2_IRQn);
    EXTI->IMR |= C6000_EXTI_MASK;
    NVIC_EnableIRQ(EXTI0_IRQn);
    NVIC_EnableIRQ(EXTI1_IRQn);
    NVIC_EnableIRQ(EXTI2_IRQn);
}

static void resetSlotTracking()
{
    engine.slotState      = SlotState::IDLE;
    engine.timeCode       = -1;
    engine.tsAgreed       = 0;
    engine.tsDisagreed    = 0;
    engine.tsLockedTS     = -1;
    engine.tickCount      = 0;
}

static void rearmReceiver()
{
    /*
     * Receive-only equivalent of the arming sequence at the end of
     * HRC6000InitDigitalDmrRx(): re-enable DMR with passive timing and arm
     * reception for the next timeslot.
     */
    C6000.writeCfgRegister(0x40, REG40_DMR_RX);
    C6000.writeCfgRegister(0x41, 0x20);
    C6000.writeCfgRegister(0x41, 0x00);
    C6000.writeCfgRegister(0x41, 0x20);
    C6000.writeCfgRegister(0x41, REG41_RX_NEXT);
}

static void incrementCrcError(uint32_t now)
{
    pthread_mutex_lock(&engine.statusMutex);
    engine.status.crcErrorCount++;
    engine.status.lastUpdateMs = now;
    pthread_mutex_unlock(&engine.statusMutex);
}

static void incrementSyncError(uint32_t now)
{
    pthread_mutex_lock(&engine.statusMutex);
    engine.status.syncErrorCount++;
    engine.status.lastUpdateMs = now;
    pthread_mutex_unlock(&engine.statusMutex);
}

static void publishCach(const HR_C6000::DmrCach &cach, uint32_t now)
{
    engine.haveCach         = true;
    engine.lastCachColorCode = cach.colorCode;
    engine.lastCachTimeSlot  = cach.timeSlot;

    pthread_mutex_lock(&engine.statusMutex);
    if(engine.status.colorCode != cach.colorCode)
    {
        engine.status.colorCode   = cach.colorCode;
        engine.status.lastUpdateMs = now;
    }
    pthread_mutex_unlock(&engine.statusMutex);
}

/*
 * Definitions used for the public status flags:
 *
 * synced:  a slot is locked, or a CRC-valid frame was received within the
 *          last SYNC_HOLD_MS (1000 ms). M1 deliberately does not filter
 *          received calls by color code: the actual CACH color code is
 *          reported in status.colorCode for the UI and the debug interface.
 * timeSlot: locked timeslot (1 or 2), else the last CACH timecode.
 * callActive: set by a captured group/private LC, refreshed by every
 *          CRC-valid SYS data event, cleared by a Terminator or after
 *          CALL_INACTIVITY_TIMEOUT_MS without valid data.
 */
static void updateDerivedStatus(uint32_t now)
{
    bool slotLocked = ((engine.slotState == SlotState::RX_1) ||
                       (engine.slotState == SlotState::RX_2)) &&
                      (engine.tsLockedTS >= 0) &&
                      (engine.tsAgreed == TS_IS_LOCKED);
    bool recent = engine.recentValidFrame &&
                  ((now - engine.lastValidFrameTickMs) <= SYNC_HOLD_MS);
    bool synced = slotLocked || recent;

    uint8_t timeSlot = 0;
    if(engine.tsLockedTS >= 0)
        timeSlot = static_cast<uint8_t>(engine.tsLockedTS + 1);
    else if(engine.haveCach)
        timeSlot = static_cast<uint8_t>(engine.lastCachTimeSlot + 1);

    pthread_mutex_lock(&engine.statusMutex);
    bool changed = (engine.status.synced != synced) ||
                   (engine.status.timeSlot != timeSlot);
    engine.status.synced  = synced;
    engine.status.timeSlot = timeSlot;
    if(changed)
        engine.status.lastUpdateMs = now;
    pthread_mutex_unlock(&engine.statusMutex);
}

static void serviceTimeouts(uint32_t now)
{
    bool expire = false;

    pthread_mutex_lock(&engine.statusMutex);
    if(engine.status.callActive &&
       ((now - engine.lastActivityTickMs) > CALL_INACTIVITY_TIMEOUT_MS))
    {
        engine.status.callActive   = false;
        engine.status.lastUpdateMs = now;
        expire = true;
    }
    pthread_mutex_unlock(&engine.statusMutex);

    if(expire)
        engine.lastActivityTickMs = now;
}

static void decodeLc(uint32_t now)
{
    uint8_t lc[HR_C6000::DMR_LC_SIZE];

    if(C6000.readDmrLc(lc) != 0)
        return;

    /*
     * OpenGD77 hrc6000HandleLCData() only treats talkgroup and private call
     * headers as QSO information. Match the exact first byte values used by
     * OpenGD77 (TG_CALL_FLAG/PC_CALL_FLAG) so that embedded data and other
     * LC opcodes do not replace the last captured call.
     */
    if((lc[0] != LC_GROUP_FLAG) && (lc[0] != LC_PRIVATE_FLAG))
        return;

    struct DMRLC parsed;
    DMRLCfromBytes(lc, &parsed);

    if((parsed.srcId == 0U) || (parsed.dstId == 0U))
        return;

    uint8_t callType = DMR_CALL_GROUP;
    if(parsed.dstId == ALL_CALL_ID)
        callType = DMR_CALL_ALL;
    else if(lc[0] == LC_PRIVATE_FLAG)
        callType = DMR_CALL_PRIVATE;

    engine.lastActivityTickMs = now;

    pthread_mutex_lock(&engine.statusMutex);
    memcpy(engine.status.lc, lc, sizeof(engine.status.lc));
    engine.status.sourceId      = parsed.srcId;
    engine.status.destinationId = parsed.dstId;
    engine.status.callType      = callType;
    engine.status.callValid     = true;
    engine.status.callActive    = true;
    engine.status.lcCount++;
    engine.status.lastUpdateMs  = now;
    pthread_mutex_unlock(&engine.statusMutex);
}

static void serviceReceivedData(uint32_t now)
{
    HR_C6000::DmrRxStatus rx;
    HR_C6000::DmrSyncType syncType;

    if(C6000.readDmrRxStatus(rx) != 0)
        return;

    /*
     * Read the sync type as required by the OpenGD77 receive path. M1 does
     * not use DMO/RMO selection or any TX behaviour, so the value is only
     * consumed here to keep the register access sequence complete.
     */
    if(C6000.readDmrSyncType(syncType) != 0)
        return;
    (void) syncType;

    if(!rx.crcValid)
    {
        incrementCrcError(now);
        return;
    }

    /*
     * A CRC-valid Terminator with LC ends the call. It also arms the slot
     * state machine for re-initialisation on the next timeslot, matching
     * OpenGD77's DMR_STATE_RX_END path.
     */
    if((rx.syncClass == SYNC_CLASS_DATA) &&
       (rx.dataType == DT_TERMINATOR_WITH_LC))
    {
        engine.lastActivityTickMs = now;
        engine.tickCount = 0;

        engine.recentValidFrame     = true;
        engine.lastValidFrameTickMs = now;

        pthread_mutex_lock(&engine.statusMutex);
        engine.status.callActive   = false;
        engine.status.lastUpdateMs = now;
        pthread_mutex_unlock(&engine.statusMutex);

        engine.slotState = SlotState::RX_END;
        return;
    }

    /*
     * Every CRC-valid data event, including voice frames whose AMBE payload
     * is not read in M1, keeps an ongoing call alive and prevents the slot
     * state machine from timing out.
     */
    engine.lastActivityTickMs = now;
    engine.tickCount = 0;

    engine.recentValidFrame     = true;
    engine.lastValidFrameTickMs = now;

    if(engine.slotState == SlotState::IDLE)
    {
        /*
         * Late entry/start of reception, as in hrc6000SysReceivedDataInt():
         * arm receive for the next timeslot and start the RX state machine.
         * The actual slot lock is acquired from the CACH timecode in
         * serviceTimeslot().
         */
        C6000.writeCfgRegister(0x41, REG41_RX_NEXT);
        resetSlotTracking();
        engine.slotState = SlotState::RX_1;
    }

    /*
     * Read the LC on every CRC-valid non-terminator frame. In OpenGD77 the
     * handler is called unconditionally for received frames; filtering of the
     * result is done by the group/private opcode check above.
     */
    decodeLc(now);
}

static void serviceSystemInterrupt()
{
    const uint32_t now = tickNow();
    uint8_t flags = 0;

    pthread_mutex_lock(&engine.statusMutex);
    engine.status.sysCount++;
    engine.status.lastUpdateMs = now;
    pthread_mutex_unlock(&engine.statusMutex);

    if(C6000.readDmrInterruptFlags(flags) != 0)
        return;

    HR_C6000::DmrCach cach;
    if(C6000.readDmrCach(cach) == 0)
        publishCach(cach, now);

    if((flags & HR_C6000::RECEIVED_DATA) != 0)
        serviceReceivedData(now);

    /*
     * SEND_REQUEST_REJECTED, SEND_START, SEND_END, POST_ACCESS,
     * RECEIVED_INFORMATION, ABNORMAL_EXIT and PHYSICAL_LAYER are ignored by
     * the receive-only M1 engine. ABNORMAL_EXIT does not end the call here:
     * the inactivity timeout or a Terminator does.
     */
    if(flags != 0)
        C6000.clearDmrInterruptFlags(flags);
}

static void serviceTimeslot()
{
    const uint32_t now = tickNow();
    HR_C6000::DmrCach cach;

    pthread_mutex_lock(&engine.statusMutex);
    engine.status.timeslotCount++;
    engine.status.lastUpdateMs = now;
    pthread_mutex_unlock(&engine.statusMutex);

    if(C6000.readDmrCach(cach) != 0)
        return;

    publishCach(cach, now);
    uint8_t receivedTimeCode = cach.timeSlot;

    if(engine.slotState == SlotState::RX_END)
    {
        rearmReceiver();
        resetSlotTracking();
        updateDerivedStatus(now);
        return;
    }

    if(engine.slotState == SlotState::IDLE)
    {
        /*
         * OpenGD77 re-initialises digital RX after START_TICK_TIMEOUT idle
         * timeslots (hrc6000TimeslotInterruptHandler, DMR_STATE_IDLE). Do the
         * same here so the C6000 keeps listening before the first valid frame
         * arrives. This is also the recovery path when no call is present.
         */
        engine.tickCount++;
        if(engine.tickCount > TS_IDLE_TICK_TIMEOUT)
        {
            rearmReceiver();
            resetSlotTracking();
        }
        updateDerivedStatus(now);
        return;
    }

    /*
     * Timeslot timecode tracking adapted from OpenGD77
     * hrc6000TimeslotInterruptHandler(): toggle the expected CACH timecode
     * and count agreements/disagreements until the slot is locked. Once
     * locked, the chip is not receiving the other slot so the CACH register
     * is not a reliable comparison (see the OpenGD77 note at the timecode
     * extraction), hence tracking stops there.
     */
    if(engine.timeCode == -1)
    {
        engine.tsAgreed    = 0;
        engine.tsDisagreed = 0;
        engine.timeCode    = receivedTimeCode;
    }
    else
    {
        engine.timeCode ^= 1;

        if(engine.tsAgreed != TS_IS_LOCKED)
        {
            if(engine.timeCode == receivedTimeCode)
            {
                if(engine.tsAgreed < (TS_STABLE_THRESHOLD + 1))
                    engine.tsAgreed++;
                if(engine.tsDisagreed > 0)
                    engine.tsDisagreed--;
            }
            else
            {
                engine.tsDisagreed++;
                if(engine.tsAgreed > 0)
                    engine.tsAgreed--;

                if(engine.tsDisagreed > TS_DISAGREE_THRESHOLD)
                {
                    engine.timeCode       = receivedTimeCode;
                    engine.tsDisagreed    = 0;
                    engine.tsAgreed       = 0;
                    engine.tsLockedTS     = -1;
                    incrementSyncError(now);
                }
            }
        }
    }

    switch(engine.slotState)
    {
        case SlotState::RX_1:
            if((engine.tsLockedTS < 0) &&
               (engine.tsAgreed > TS_STABLE_THRESHOLD))
            {
                engine.tsLockedTS = engine.timeCode;
                engine.tsAgreed   = TS_IS_LOCKED;
            }

            if(engine.tsAgreed == TS_IS_LOCKED)
            {
                C6000.writeCfgRegister(0x41, REG41_IDLE_NEXT);
                engine.slotState = SlotState::RX_2;
            }
            break;

        case SlotState::RX_2:
            C6000.writeCfgRegister(0x41, REG41_RX_NEXT);
            engine.slotState = SlotState::RX_1;
            break;

        default:
            break;
    }

    engine.tickCount++;
    if(((engine.slotState == SlotState::RX_1) ||
        (engine.slotState == SlotState::RX_2)) &&
       (engine.tickCount > TS_END_TICK_TIMEOUT))
    {
        /*
         * No valid SYS data for about 390 ms: return to idle and re-arm the
         * receiver as OpenGD77's RX timeout path does.
         */
        incrementSyncError(now);
        rearmReceiver();
        resetSlotTracking();
    }

    updateDerivedStatus(now);
}

static void *dmrWorker(void *arg)
{
    (void) arg;

    for(;;)
    {
        bool startRequested = false;

        pthread_mutex_lock(&engine.stateMutex);
        if(engine.startPending)
        {
            engine.startPending = false;
            startRequested      = true;
        }
        pthread_mutex_unlock(&engine.stateMutex);

        if(startRequested)
        {
            int result;

            pthread_mutex_lock(&engine.serviceMutex);
            configureExti();

            C6000.dmrMode();
            result = C6000.setDmrColorCode(engine.config.colorCode);
            if(result == 0)
                result = C6000.clearDmrInterruptFlags(0xFF);

            if(result == 0)
            {
                resetSlotTracking();
                engine.lastActivityTickMs   = tickNow();
                engine.lastValidFrameTickMs = 0;
                engine.recentValidFrame     = false;
                engine.haveCach             = false;
                engine.lastCachColorCode    = 0;
                engine.lastCachTimeSlot     = 0;

                pthread_mutex_lock(&engine.statusMutex);
                memset(&engine.status, 0, sizeof(engine.status));
                engine.status.running      = true;
                engine.status.lastUpdateMs = tickNow();
                pthread_mutex_unlock(&engine.statusMutex);

                engine.running = true;
                engine.irqEvents.store(0, std::memory_order_release);
                enableExti();
            }
            else
            {
                engine.running = false;
                disableExti();

                pthread_mutex_lock(&engine.statusMutex);
                memset(&engine.status, 0, sizeof(engine.status));
                engine.status.running      = false;
                engine.status.lastUpdateMs = tickNow();
                pthread_mutex_unlock(&engine.statusMutex);
            }
            pthread_mutex_unlock(&engine.serviceMutex);

            pthread_mutex_lock(&engine.stateMutex);
            engine.startResult   = result;
            engine.startComplete = true;
            pthread_cond_broadcast(&engine.stateCond);
            pthread_mutex_unlock(&engine.stateMutex);
        }

        pthread_mutex_lock(&engine.serviceMutex);
        if(engine.running)
        {
            uint32_t events = engine.irqEvents.exchange(
                0, std::memory_order_acquire);
            if((events & EVENT_SYS) != 0)
                serviceSystemInterrupt();
            if((events & EVENT_TS) != 0)
                serviceTimeslot();
            /* EVENT_RF_TX is deliberately not serviced: M1 is receive-only. */

            const uint32_t now = tickNow();
            serviceTimeouts(now);
            updateDerivedStatus(now);
        }
        pthread_mutex_unlock(&engine.serviceMutex);

        sleepFor(0, 1);
    }

    return nullptr;
}

static int ensureWorker()
{
    int result = 0;

    pthread_mutex_lock(&engine.stateMutex);
    if(!engine.workerCreated)
    {
        pthread_attr_t attr;
        struct sched_param param;

        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, DMR_WORKER_STACK_SIZE);

        #ifdef _MIOSIX
        param.sched_priority = THREAD_PRIO_HIGH;
        pthread_attr_setschedparam(&attr, &param);
        #else
        (void) param;
        #endif

        int createResult = pthread_create(&engine.workerThread, &attr,
                                          dmrWorker, nullptr);
        pthread_attr_destroy(&attr);

        if(createResult == 0)
            engine.workerCreated = true;
        else
            result = -createResult;
    }
    pthread_mutex_unlock(&engine.stateMutex);

    return result;
}

/*
 * Miosix expects the C++-mangled EXTI handler symbols (the vector table in
 * platform/mcu/STM32F4xx/boot/startup.cpp declares them as C++ functions).
 * The handlers only acknowledge the EXTI line, record the event timestamp
 * and set a lock-free event flag. They never access SPI, mutexes, UI or
 * audio.
 */
void EXTI0_IRQHandler()
{
    if((EXTI->PR & EXTI_PR_PR0) != 0)
    {
        EXTI->PR = EXTI_PR_PR0;
        engine.tsIrqTick.store(tickNow(), std::memory_order_relaxed);
        engine.irqEvents.fetch_or(EVENT_TS, std::memory_order_release);
    }
}

void EXTI1_IRQHandler()
{
    if((EXTI->PR & EXTI_PR_PR1) != 0)
    {
        EXTI->PR = EXTI_PR_PR1;
        engine.sysIrqTick.store(tickNow(), std::memory_order_relaxed);
        engine.irqEvents.fetch_or(EVENT_SYS, std::memory_order_release);
    }
}

void EXTI2_IRQHandler()
{
    if((EXTI->PR & EXTI_PR_PR2) != 0)
    {
        EXTI->PR = EXTI_PR_PR2;
        engine.rfTxIrqTick.store(tickNow(), std::memory_order_relaxed);
        engine.irqEvents.fetch_or(EVENT_RF_TX, std::memory_order_release);
    }
}

int dmrEngineStart(const struct dmrEngineConfig *config)
{
    if(config == nullptr)
        return -EINVAL;
    if(config->colorCode > 0x0FU)
        return -EINVAL;
    if(config->timeSlot > 2U)
        return -EINVAL;

    int result = ensureWorker();
    if(result != 0)
        return result;

    /*
     * Stop the running slot service before changing the configuration. The
     * worker is the only context that touches the C6000 SPI, so holding
     * serviceMutex here waits for any in-flight service to complete.
     */
    disableExti();

    pthread_mutex_lock(&engine.serviceMutex);
    engine.running = false;
    engine.irqEvents.store(0, std::memory_order_release);
    engine.config  = *config;
    pthread_mutex_unlock(&engine.serviceMutex);

    pthread_mutex_lock(&engine.stateMutex);
    engine.startPending  = true;
    engine.startComplete = false;
    while(!engine.startComplete)
        pthread_cond_wait(&engine.stateCond, &engine.stateMutex);
    result = engine.startResult;
    pthread_mutex_unlock(&engine.stateMutex);

    return result;
}

void dmrEngineStop(void)
{
    /*
     * Mask the EXTI lines first so no new interrupt can latch an event, then
     * wait for any in-flight worker service (which may still be using SPI)
     * before marking the engine stopped. The worker thread itself stays alive
     * and sleeps until the next dmrEngineStart().
     */
    pthread_mutex_lock(&engine.serviceMutex);
    engine.running = false;
    disableExti();
    engine.irqEvents.store(0, std::memory_order_release);
    pthread_mutex_unlock(&engine.serviceMutex);

    pthread_mutex_lock(&engine.statusMutex);
    engine.status.running      = false;
    engine.status.lastUpdateMs = tickNow();
    pthread_mutex_unlock(&engine.statusMutex);
}

void dmrEngineGetStatus(struct dmrEngineStatus *status)
{
    if(status == nullptr)
        return;

    pthread_mutex_lock(&engine.statusMutex);
    *status = engine.status;
    pthread_mutex_unlock(&engine.statusMutex);
}

/*
 * Clears the counters and the last captured call information. The live state
 * fields (running, synced, colorCode, timeSlot) are left untouched.
 */
void dmrEngineResetStats(void)
{
    const uint32_t now = tickNow();

    pthread_mutex_lock(&engine.statusMutex);
    engine.status.timeslotCount  = 0;
    engine.status.sysCount       = 0;
    engine.status.lcCount        = 0;
    engine.status.crcErrorCount  = 0;
    engine.status.syncErrorCount = 0;

    engine.status.callValid      = false;
    engine.status.callActive     = false;
    engine.status.callType       = DMR_CALL_NONE;
    memset(engine.status.lc, 0, sizeof(engine.status.lc));
    engine.status.sourceId       = 0;
    engine.status.destinationId  = 0;
    engine.status.lastUpdateMs   = now;
    pthread_mutex_unlock(&engine.statusMutex);
}
