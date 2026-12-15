/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_DMR_H
#define OPMODE_DMR_H

#include "interfaces/dmr.h"
#include "OpMode.hpp"
#include <atomic>

/**
 * Specialisation of the OpMode class for the management of the receive-only
 * DMR operating mode.
 */
class OpMode_DMR : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_DMR();

    /**
     * Destructor.
     */
    ~OpMode_DMR();

    /**
     * Enable the operating mode.
     *
     * Application must ensure this function is being called when entering the
     * new operating mode and always before the first call of "update".
     */
    virtual void enable() override;

    /**
     * Disable the operating mode.
     *
     * Stops the DMR receive engine and leaves the radio, the audio amplifier
     * and the microphone in OFF state.
     *
     * Application must ensure this function is being called when exiting the
     * current operating mode.
     */
    virtual void disable() override;

    /**
     * Update the internal FSM and publish the receive engine status.
     *
     * This function never blocks waiting for the engine and never keys the
     * transmitter: M1 is receive-only.
     *
     * @param status: pointer to the rtxStatus_t structure containing the
     * current RTX status. Internal FSM may change the current value of the
     * opStatus flag.
     * @param newCfg: flag used inform the internal FSM that a new RTX
     * configuration has been applied.
     */
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    /**
     * Get the mode identifier corresponding to the OpMode class.
     *
     * @return the corresponding flag from the opmode enum.
     */
    virtual opmode getID() override
    {
        return OPMODE_DMR;
    }

    /**
     * Check if RX squelch is open.
     *
     * @return true if a synchronized DMR call is currently active.
     */
    virtual bool rxSquelchOpen() override
    {
        return squelchOpen.load(std::memory_order_acquire);
    }

private:
    /**
     * Apply the current configuration and start the DMR receive engine.
     *
     * @param status: pointer to the current RTX status.
     */
    void startEngine(const rtxStatus_t *status);

    /**
     * Stop the DMR receive engine and clear the squelch flag.
     */
    void stopEngine();

    /**
     * Copy the engine status into the read-only rtxStatus fields.
     *
     * @param status: pointer to the current RTX status.
     */
    void copyEngineStatus(rtxStatus_t *status);

    /**
     * Clear the DMR read-only status fields.
     *
     * @param status: pointer to the current RTX status.
     */
    static void clearStatus(rtxStatus_t *status);

    // Number of 30 ms update steps between engine start retries.
    static constexpr uint8_t ENGINE_RETRY_STEPS = 33;

    bool engineStarted;              ///< Engine start succeeded.
    bool startRx;                    ///< Enter RX on the next update.
    uint8_t startRetryTimer;         ///< Update steps before retrying start.
    struct dmrEngineConfig config;   ///< Configuration passed to the engine.
    std::atomic<bool> squelchOpen;   ///< RX squelch state for other threads.
};

#endif /* OPMODE_DMR_H */
