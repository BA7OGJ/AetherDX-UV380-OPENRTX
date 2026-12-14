/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Host side tool generating an APRS beacon as raw PCM audio, so that the
 * AX.25 encoder and the AFSK modulator can be checked with an external
 * decoder such as multimon-ng before touching any hardware.
 *
 * Example:
 *   aprs_gen -c N0CALL -o /tmp/beacon.raw
 *   multimon-ng -t raw -c -a AFSK1200 /tmp/beacon.raw
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include "protocols/APRS/Afsk1200.hpp"
#include "protocols/APRS/Ax25Frame.hpp"

static constexpr uint32_t DEFAULT_RATE = 22050;

static void printHelp()
{
    puts("Usage: aprs_gen [options]");
    puts("  -o <file>    output file, raw PCM signed 16 bit little endian");
    puts("  -c <call>    source callsign, default N0CALL");
    puts("  -t <text>    information field, default is a position report");
    puts("  -s <rate>    sample rate in Hz, default 22050");
    puts("  -h           print this help");
}

int main(int argc, char *argv[])
{
    const char *outPath  = nullptr;
    const char *callsign = "N0CALL";
    const char *text     = "!4903.50N/07201.75W-OpenRTX APRS test";
    uint32_t    rate     = DEFAULT_RATE;

    int opt;

    while ((opt = getopt(argc, argv, "o:c:t:s:h")) != -1)
    {
        switch (opt)
        {
            case 'o':
                outPath = optarg;
                break;

            case 'c':
                callsign = optarg;
                break;

            case 't':
                text = optarg;
                break;

            case 's':
                rate = static_cast<uint32_t>(atoi(optarg));
                break;

            case 'h':
                printHelp();
                return 0;

            default:
                printHelp();
                return -1;
        }
    }

    if ((outPath == nullptr) || (rate == 0))
    {
        puts("Error: missing output file or invalid sample rate");
        printHelp();
        return -1;
    }

    aprs::Ax25Frame frame;

    if (frame.setDestination("APRS", 0) == false)
    {
        puts("Error: cannot set destination address");
        return -1;
    }

    if (frame.setSource(callsign, 0) == false)
    {
        puts("Error: invalid source callsign");
        return -1;
    }

    if (frame.addDigipeater("WIDE1", 1) == false)
    {
        puts("Error: cannot add digipeater");
        return -1;
    }

    if (frame.setInfo(text) == false)
    {
        puts("Error: information field too long");
        return -1;
    }

    uint8_t bits[aprs::Ax25Frame::MAX_BITS / 8];

    /* Opening flags double as the transmitter delay. */
    const size_t length = frame.encode(bits, sizeof(bits), 32);

    if (length == 0)
    {
        puts("Error: encoding failed");
        return -1;
    }

    aprs::Afsk1200 modulator(rate);
    modulator.start(bits, length * 8);

    FILE *out = fopen(outPath, "wb");

    if (out == nullptr)
    {
        printf("Error: cannot open %s\n", outPath);
        return -1;
    }

    size_t samples = 0;

    while (modulator.running())
    {
        /* Scale the unsigned sample to a signed 16 bit value. */
        const int16_t sample = static_cast<int16_t>(
                               (static_cast<int>(modulator.sample()) - 128)
                               * 256);

        if (fwrite(&sample, sizeof(sample), 1, out) != 1)
        {
            puts("Error: write failed");
            fclose(out);
            return -1;
        }

        samples++;
    }

    fclose(out);

    printf("Encoded %zu bits into %zu samples at %u Hz (%.2f s)\n",
           length * 8, samples, rate,
           static_cast<double>(samples) / static_cast<double>(rate));

    return 0;
}
