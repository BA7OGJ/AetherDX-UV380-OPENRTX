/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_FM_H
#define OPMODE_FM_H

#include "core/audio_path.h"
#include "hwconfig.h"
#include "OpMode.hpp"
#ifdef CONFIG_APRS
#include "protocols/APRS/AprsRx.hpp"
#endif

/**
 * Specialisation of the OpMode class for the management of analog FM operating
 * mode.
 */

class OpMode_FM : public OpMode
{
public:

    /**
     * Constructor.
     */
    OpMode_FM();

    /**
     * Destructor.
     */
    ~OpMode_FM();

    /**
     * Enable the operating mode.
     *
     * Application must ensure this function is being called when entering the
     * new operating mode and always before the first call of "update".
     */
    virtual void enable() override;

    /**
     * Disable the operating mode. This function ensures that, after being
     * called, the radio, the audio amplifier and the microphone are in OFF state.
     *
     * Application must ensure this function is being called when exiting the
     * current operating mode.
     */
    virtual void disable() override;

    /**
     * Update the internal FSM.
     * Application code has to call this function periodically, to ensure proper
     * functionality.
     *
     * @param status: pointer to the rtxStatus_t structure containing the current
     * RTX status. Internal FSM may change the current value of the opStatus flag.
     * @param newCfg: flag used inform the internal FSM that a new RTX configuration
     * has been applied.
     */
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    /**
     * Get the mode identifier corresponding to the OpMode class.
     *
     * @return the corresponding flag from the opmode enum.
     */
    virtual opmode getID() override
    {
        return OPMODE_FM;
    }

    /**
     * Check if RX squelch is open.
     *
     * @return true if RX squelch is open.
     */
    virtual bool rxSquelchOpen() override;

private:

    /**
     * State of the APRS beacon transmitter.
     */
    enum BeaconState
    {
        BEACON_IDLE,    ///< No beacon in progress.
        BEACON_TXDELAY, ///< Transmitter keyed, waiting for the modulator.
        BEACON_SENDING, ///< Bit stream being modulated.
        BEACON_TAIL,    ///< Waiting the tail time before unkeying.
    };

    /**
     * Advance the APRS beacon state machine, if enabled on this target.
     *
     * @param status: pointer to the current RTX status.
     */
    void updateBeacon(rtxStatus_t *const status);

#ifdef CONFIG_APRS
    /** Open the APRS receive audio stream, if not already open. */
    void startAprsRx();

    /** Close the APRS receive audio stream and reset the decoder. */
    void stopAprsRx();

    /**
     * Advance the APRS receiver, decoding and storing completed packets.
     *
     * @param status: pointer to the current RTX status.
     */
    void updateAprsRx(rtxStatus_t *const status);

    aprs::AprsRx aprsReceiver; ///< AFSK1200 receiver and packet parser.
#endif

    bool   rfSqlOpen;   ///< Flag for RF squelch status (analog squelch).
    bool   sqlOpen;     ///< Flag for squelch status.
    bool   enterRx;     ///< Flag for RX management.
    pathId rxAudioPath; ///< Audio path ID for RX
    pathId txAudioPath; ///< Audio path ID for TX
    BeaconState beaconState; ///< APRS beacon transmitter state.
    uint8_t     beaconTimer; ///< Countdown used by the beacon timeouts.
    uint16_t    beaconSteps; ///< Time spent modulating, for the abort watchdog.
    uint32_t    beaconAutoTicks; ///< Update steps since the last periodic beacon.
};

#endif /* OPMODE_FM_H */
