/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_H
#define DMR_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Number of bytes in a DMR link control word. */
#define DMR_ENGINE_LC_SIZE 12

/**
 * DMR call type reported by the receive engine.
 */
enum dmrCallType
{
    DMR_CALL_NONE    = 0,  ///< No call information available.
    DMR_CALL_GROUP   = 1,  ///< Group (talkgroup) call.
    DMR_CALL_PRIVATE = 2,  ///< Private call.
    DMR_CALL_ALL     = 3   ///< All-calls broadcast.
};

/**
 * Configuration applied when the DMR receive engine is started.
 */
struct dmrEngineConfig
{
    uint32_t selfId;         ///< Local DMR ID, zero if not configured.
    uint32_t destinationId;  ///< Selected destination, zero when monitoring.
    uint8_t  colorCode;      ///< Expected color code, 0 to 15.
    uint8_t  timeSlot;       ///< Expected time slot, 1 or 2; 0 accepts both.
};

/**
 * Last DMR receive state and captured call information.
 */
struct dmrEngineStatus
{
    bool     running;          ///< Engine has been started and is active.
    bool     synced;           ///< Slot synchronization or recent valid frame.
    bool     callValid;        ///< Last captured LC is usable.
    bool     callActive;       ///< A call is currently in progress.
    uint8_t  callType;         ///< One of enum dmrCallType.
    uint8_t  colorCode;        ///< Received color code.
    uint8_t  timeSlot;         ///< Received time slot, 1 or 2.
    uint8_t  lc[DMR_ENGINE_LC_SIZE]; ///< Raw link control bytes.
    uint32_t sourceId;         ///< Source DMR ID from the last LC.
    uint32_t destinationId;    ///< Destination DMR ID or talkgroup.
    uint32_t timeslotCount;    ///< C6000 timeslot interrupts serviced.
    uint32_t sysCount;         ///< C6000 system interrupts serviced.
    uint32_t lcCount;          ///< Valid LC words captured.
    uint32_t crcErrorCount;    ///< Received frames rejected by CRC.
    uint32_t syncErrorCount;   ///< Slot synchronization errors observed.
    uint32_t lastUpdateMs;     ///< Timestamp of the last status update.
};

/**
 * Start the DMR receive engine and enable the C6000 interrupt lines.
 *
 * @param config: receive configuration.
 * @return zero on success, a negative error code otherwise.
 */
int dmrEngineStart(const struct dmrEngineConfig *config);

/**
 * Stop the DMR receive engine and disable the C6000 interrupt lines.
 */
void dmrEngineStop(void);

/**
 * Copy the latest DMR receive status.
 *
 * This function is safe to call from the RTX or debug threads.
 *
 * @param status: destination structure.
 */
void dmrEngineGetStatus(struct dmrEngineStatus *status);

/**
 * Clear all DMR receive statistics and captured call information.
 */
void dmrEngineResetStats(void);

#ifdef __cplusplus
}
#endif

#endif /* DMR_H */
