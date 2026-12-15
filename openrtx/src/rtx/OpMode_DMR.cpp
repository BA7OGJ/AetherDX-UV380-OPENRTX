/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "rtx/OpMode_DMR.hpp"
#include "rtx/rtx.h"
#include <cstring>

OpMode_DMR::OpMode_DMR() : engineStarted(false), startRx(false),
                           startRetryTimer(0), squelchOpen(false)
{
    config.selfId = 0;
    config.destinationId = 0;
    config.colorCode = 1;
    config.timeSlot = 1;
}

OpMode_DMR::~OpMode_DMR()
{
}

void OpMode_DMR::enable()
{
    startRx = true;
    engineStarted = false;
    startRetryTimer = 0;
    squelchOpen.store(false, std::memory_order_release);
}

void OpMode_DMR::disable()
{
    stopEngine();
    startRx = false;
    startRetryTimer = 0;
    platform_ledOff(GREEN);
    platform_ledOff(RED);
    radio_disableRtx();
}

void OpMode_DMR::update(rtxStatus_t *const status, const bool newCfg)
{
    switch (status->opStatus)
    {
        case OFF:
            radio_disableRtx();

            if (startRx == false)
            {
                if (engineStarted)
                    stopEngine();
                clearStatus(status);
                platform_ledOff(GREEN);
                platform_ledOff(RED);
                sleepFor(0u, 30u);
                return;
            }

            radio_enableRx();
            status->opStatus = RX;
            startRx = false;
            clearStatus(status);
            break;

        case TX:
            /*
             * M1 is receive-only: ignore PTT and never key the transmitter.
             * Return to RX if something else requested the TX state.
             */
            radio_disableRtx();
            radio_enableRx();
            status->opStatus = RX;
            break;

        case RX:
            break;

        default:
            status->opStatus = OFF;
            radio_disableRtx();
            if (engineStarted)
                stopEngine();
            clearStatus(status);
            platform_ledOff(GREEN);
            platform_ledOff(RED);
            break;
    }

    if (status->opStatus == RX)
    {
        if (newCfg)
        {
            if (engineStarted)
                stopEngine();
            startRetryTimer = 0;
        }

        if (engineStarted == false)
        {
            if (startRetryTimer > 0)
            {
                startRetryTimer--;
            }
            else
            {
                startEngine(status);
                if (engineStarted == false)
                    startRetryTimer = ENGINE_RETRY_STEPS;
            }
        }

        copyEngineStatus(status);

        if (status->callActive)
        {
            platform_ledOn(GREEN);
            platform_ledOff(RED);
        }
        else
        {
            platform_ledOff(GREEN);
            platform_ledOff(RED);
        }
    }

    sleepFor(0u, 30u);
}

void OpMode_DMR::startEngine(const rtxStatus_t *status)
{
    config.selfId = status->selfId;
    config.destinationId = status->destinationId;
    config.colorCode = status->colorCode;
    config.timeSlot = status->timeSlot;

    engineStarted = (dmrEngineStart(&config) == 0);
    if (engineStarted == false)
        squelchOpen.store(false, std::memory_order_release);
}

void OpMode_DMR::stopEngine()
{
    dmrEngineStop();
    engineStarted = false;
    squelchOpen.store(false, std::memory_order_release);
}

void OpMode_DMR::copyEngineStatus(rtxStatus_t *status)
{
    struct dmrEngineStatus engineStatus;
    memset(&engineStatus, 0, sizeof(engineStatus));
    dmrEngineGetStatus(&engineStatus);

    status->synced = engineStatus.synced;
    status->callValid = engineStatus.callValid;
    status->callActive = engineStatus.callActive;
    status->callType = engineStatus.callType;
    status->rxColorCode = engineStatus.colorCode;
    status->rxTimeSlot = engineStatus.timeSlot;
    status->rxSourceId = engineStatus.sourceId;
    status->rxDestinationId = engineStatus.destinationId;
    memcpy(status->lc, engineStatus.lc, sizeof(status->lc));

    squelchOpen.store(status->callActive && status->synced,
                      std::memory_order_release);
}

void OpMode_DMR::clearStatus(rtxStatus_t *status)
{
    status->synced = false;
    status->callValid = false;
    status->callActive = false;
    status->callType = static_cast<uint8_t>(DMR_CALL_NONE);
    status->rxColorCode = 0;
    status->rxTimeSlot = 0;
    status->rxSourceId = 0;
    status->rxDestinationId = 0;
    memset(status->lc, 0, sizeof(status->lc));
}
