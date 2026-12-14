/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/Slicer.hpp"

namespace aprs
{

Slicer::Slicer() :
    lastSample(0),
    clock(0),
    dcdCrossings(0),
    dcdBitTimer(0)
{
}

Slicer::~Slicer()
{
}

void Slicer::reset()
{
    lastSample   = 0;
    clock        = 0;
    dcdCrossings = 0;
    dcdBitTimer  = 0;
}

int8_t Slicer::slice(const int16_t input)
{
    int8_t result = -1;

    clock++;

    /* Once the symbol centre is reached, make a bit decision. */
    if (clock >= static_cast<int8_t>(ROLLOVER_THRESH))
    {
        clock -= SAMPLES_PER_SYMBOL;

        if (dcdBitTimer > 0)
            dcdBitTimer--;

        result = (input >= 0) ? 1 : 0;
    }

    /* Zero crossing of the baseband: nudge the clock towards it. */
    const bool crossing = ((lastSample < 0) != (input < 0));

    if (crossing)
    {
        if ((clock >= NUDGE_THRESH) || (clock <= -NUDGE_THRESH))
        {
            clock += (clock > 0) ? -NUDGE : NUDGE;
            dcdCrossings = 0;
        }
        else
        {
            dcdCrossings++;

            if (dcdCrossings >= static_cast<int8_t>(DCD_THRESH))
            {
                dcdBitTimer  = DCD_BITS;
                dcdCrossings = 0;
            }
        }
    }

    lastSample = input;

    return result;
}

bool Slicer::getDCD() const
{
    return dcdBitTimer > 0;
}

bool Slicer::carrierDetected() const
{
    return getDCD();
}

} // namespace aprs
