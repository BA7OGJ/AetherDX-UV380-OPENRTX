/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/aprs_debug.h"

#if defined(CONFIG_APRS) && defined(CONFIG_APRS_DEBUG)

#include "core/state.h"
#include "core/threads.h"
#include "core/version.h"
#include "drivers/usb_vcom.h"
#include "interfaces/delays.h"
#ifdef CONFIG_DMR
#include "interfaces/dmr.h"
#endif
#include "protocols/APRS/aprs_rx_store.h"
#ifdef CONFIG_APRS_KISS
#include "protocols/APRS/kiss_tnc.h"
#endif
#include "rtx/rtx.h"
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <pthread.h>

/** Maximum length of a command line, excluding the terminator. */
static constexpr size_t DEBUG_COMMAND_LEN = 32;

/** Size of the buffer used to format one response line. */
static constexpr size_t DEBUG_LINE_LEN = 192;

/** Size of one USB CDC bulk packet. */
static constexpr size_t VCOM_PACKET_SIZE = 64;

/** Length of the truncated last packet source field. */
static constexpr size_t LAST_SOURCE_LEN = 16;

/** Length of the truncated last packet information field. */
static constexpr size_t LAST_INFO_LEN = 80;

/** Stack size of the debug thread. */
static constexpr uint32_t DEBUG_THREAD_STACK = 3072;

/** Poll interval while no command is pending, in milliseconds. */
static constexpr uint32_t DEBUG_POLL_MS = 20;

#ifdef CONFIG_APRS_KISS
static constexpr uint8_t KISS_FEND = 0xC0U;     ///< KISS frame delimiter.
static constexpr uint8_t KISS_FESC = 0xDBU;     ///< KISS escape byte.
static constexpr uint8_t KISS_TFEND = 0xDCU;    ///< Escaped frame delimiter.
static constexpr uint8_t KISS_TFESC = 0xDDU;    ///< Escaped escape byte.
static constexpr uint8_t KISS_CMD_DATA = 0x00U; ///< Port 0 data command.
static constexpr size_t KISS_FRAME_BUFFER_SIZE = APRS_KISS_MAX_FRAME + 1U;
static constexpr size_t KISS_OUT_BUFFER_SIZE = (APRS_KISS_MAX_FRAME * 2U) + 3U;

/**
 * State of the KISS frame parser for bytes received from the USB host.
 */
struct KissParser {
    uint8_t frame[KISS_FRAME_BUFFER_SIZE]; ///< Command and payload bytes.
    size_t length;                         ///< Bytes in the current frame.
    bool inFrame;                          ///< True after an opening FEND.
    bool escape;                           ///< True after an escape byte.
    bool overflow;                         ///< True if the frame is too long.
};

static KissParser kissParser;
static uint8_t kissRxFrame[APRS_KISS_MAX_FRAME];
static uint8_t kissOutBuffer[KISS_OUT_BUFFER_SIZE];
#endif

static std::atomic<bool> rxThreadStarted(false);
static std::atomic<bool> rxWant(false);
static std::atomic<int32_t> rxStream(-1);
static std::atomic<int32_t> rxPath(-1);
static std::atomic<int32_t> rxPathStatus(-1);
static std::atomic<uint32_t> rxOpenErrors(0);
static std::atomic<uint32_t> rxReadErrors(0);
static std::atomic<uint32_t> rxSamples(0);
static std::atomic<uint32_t> rxBlocks(0);
static std::atomic<int16_t> rxMin(0);
static std::atomic<int16_t> rxMax(0);
static std::atomic<int16_t> rxRms(0);
static std::atomic<uint32_t> rxDecoded(0);
static std::atomic<bool> rxCarrier(false);

/**
 * Write one buffer to VCOM, split into USB CDC packets.
 *
 * @param data: data to write.
 * @param length: number of bytes to write.
 * @return true on success, false on VCOM write failure.
 */
static bool writeAll(const char *data, const size_t length)
{
    size_t offset = 0;

    while (offset < length) {
        size_t chunk = length - offset;
        if (chunk > VCOM_PACKET_SIZE)
            chunk = VCOM_PACKET_SIZE;

        const ssize_t written = vcom_writeBlock(data + offset, chunk);
        if (written != static_cast<ssize_t>(chunk))
            return false;

        offset += chunk;
    }

    return true;
}

/**
 * Format and write one response line.
 *
 * @param format: printf-style format string.
 * @return true on success, false on formatting or write failure.
 */
static bool emitLine(const char *format, ...)
{
    char line[DEBUG_LINE_LEN];

    va_list args;
    va_start(args, format);
    const int length = std::vsnprintf(line, sizeof(line), format, args);
    va_end(args);

    if ((length < 0) || (static_cast<size_t>(length) >= sizeof(line)))
        return false;

    return writeAll(line, static_cast<size_t>(length));
}

/**
 * Copy a string replacing non-printable characters and truncating it.
 *
 * @param dst: destination buffer.
 * @param dstSize: size of the destination buffer.
 * @param src: source string.
 * @param maxLen: maximum number of source characters to copy.
 */
static void sanitize(char *dst, const size_t dstSize, const char *src,
                     const size_t maxLen)
{
    size_t limit = maxLen;

    if (limit > (dstSize - 1))
        limit = dstSize - 1;

    size_t i = 0;
    while ((i < limit) && (src[i] != '\0')) {
        const unsigned char c = static_cast<unsigned char>(src[i]);
        if ((c >= 32) && (c <= 126))
            dst[i] = static_cast<char>(c);
        else
            dst[i] = '.';
        i++;
    }

    dst[i] = '\0';
}

/**
 * Return the printable name of an rtx operating status.
 *
 * @param opStatus: operating status value.
 * @return status name.
 */
static const char *opStatusName(const uint8_t opStatus)
{
    switch (opStatus) {
        case OFF:
            return "OFF";
        case RX:
            return "RX";
        case TX:
            return "TX";
        default:
            return "UNKNOWN";
    }
}

#ifdef CONFIG_DMR
/**
 * Return the printable name of an rtx operating mode.
 *
 * @param opMode: operating mode value.
 * @return mode name.
 */
static const char *opModeName(const uint8_t opMode)
{
    switch (opMode) {
        case OPMODE_NONE:
            return "NONE";
        case OPMODE_FM:
            return "FM";
        case OPMODE_DMR:
            return "DMR";
        case OPMODE_M17:
            return "M17";
        default:
            return "UNKNOWN";
    }
}

/**
 * Return the printable name of a DMR call type.
 *
 * @param callType: call type value.
 * @return call type name.
 */
static const char *dmrCallTypeName(const uint8_t callType)
{
    switch (callType) {
        case DMR_CALL_NONE:
            return "NONE";
        case DMR_CALL_GROUP:
            return "GROUP";
        case DMR_CALL_PRIVATE:
            return "PRIVATE";
        case DMR_CALL_ALL:
            return "ALL";
        default:
            return "UNKNOWN";
    }
}

/**
 * Format a link control word as lowercase hexadecimal.
 *
 * @param dst: destination buffer, at least length * 2 + 1 bytes.
 * @param lc: link control bytes.
 * @param length: number of link control bytes.
 */
static void formatLcHex(char *dst, const uint8_t *lc, const size_t length)
{
    static const char hex[] = "0123456789abcdef";

    for (size_t i = 0; i < length; i++) {
        dst[i * 2] = hex[(lc[i] >> 4) & 0x0f];
        dst[i * 2 + 1] = hex[lc[i] & 0x0f];
    }

    dst[length * 2] = '\0';
}

/**
 * Send the DMR debug snapshot.
 */
static void sendDmrSnapshot(void)
{
    struct dmrEngineStatus dmrStatus;
    dmrEngineGetStatus(&dmrStatus);

    const rtxStatus_t *status = rtx_getStatus();
    char lc[(DMR_ENGINE_LC_SIZE * 2) + 1];
    formatLcHex(lc, dmrStatus.lc, DMR_ENGINE_LC_SIZE);

    if (emitLine("DMR fw=%s\r\n", aetherdxVersion) == false)
        return;

    if (emitLine("DMR op_status=%s\r\n", opStatusName(status->opStatus))
        == false)
        return;

    if (emitLine("DMR op_mode=%s\r\n", opModeName(status->opMode)) == false)
        return;

    if (emitLine("DMR running=%d\r\n", dmrStatus.running ? 1 : 0) == false)
        return;

    if (emitLine("DMR synced=%d\r\n", dmrStatus.synced ? 1 : 0) == false)
        return;

    if (emitLine("DMR call_valid=%d\r\n", dmrStatus.callValid ? 1 : 0) == false)
        return;

    if (emitLine("DMR call_active=%d\r\n", dmrStatus.callActive ? 1 : 0)
        == false)
        return;

    if (emitLine("DMR call_type=%s\r\n", dmrCallTypeName(dmrStatus.callType))
        == false)
        return;

    if (emitLine("DMR color_code=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.colorCode))
        == false)
        return;

    if (emitLine("DMR time_slot=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.timeSlot))
        == false)
        return;

    if (emitLine("DMR src=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.sourceId))
        == false)
        return;

    if (emitLine("DMR dst=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.destinationId))
        == false)
        return;

    if (emitLine("DMR lc=%s\r\n", lc) == false)
        return;

    if (emitLine("DMR ts_count=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.timeslotCount))
        == false)
        return;

    if (emitLine("DMR sys_count=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.sysCount))
        == false)
        return;

    if (emitLine("DMR lc_count=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.lcCount))
        == false)
        return;

    if (emitLine("DMR crc_errors=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.crcErrorCount))
        == false)
        return;

    if (emitLine("DMR sync_errors=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.syncErrorCount))
        == false)
        return;

    if (emitLine("DMR last_update_ms=%lu\r\n",
                 static_cast<unsigned long>(dmrStatus.lastUpdateMs))
        == false)
        return;

    emitLine("DMR end=1\r\n");
}
#endif

/**
 * Send the APRS debug snapshot.
 */
static void sendSnapshot(void)
{
    const rtxStatus_t *status = rtx_getStatus();
    const bool squelch = rtx_rxSquelchOpen();
    const uint8_t storeCount = aprsRxStoreCount();
    struct aprsRxRecord record;
    const bool haveRecord = aprsRxStoreGet(0, &record);

    char source[LAST_SOURCE_LEN];
    char info[LAST_INFO_LEN];
    source[0] = '\0';
    info[0] = '\0';
    if (haveRecord) {
        sanitize(source, sizeof(source), record.source, sizeof(source) - 1);
        sanitize(info, sizeof(info), record.info, sizeof(info) - 1);
    }

    if (emitLine("APRS fw=%s\r\n", aetherdxVersion) == false)
        return;

    if (emitLine("APRS aprs_en=%lu\r\n",
                 static_cast<unsigned long>(state.settings.aprsRxEnabled))
        == false)
        return;

    if (emitLine("APRS op_status=%s\r\n", opStatusName(status->opStatus))
        == false)
        return;

    if (emitLine("APRS worker_started=%d\r\n",
                 rxThreadStarted.load(std::memory_order_relaxed) ? 1 : 0)
        == false)
        return;

    if (emitLine("APRS want=%d\r\n",
                 rxWant.load(std::memory_order_relaxed) ? 1 : 0)
        == false)
        return;

    if (emitLine("APRS stream=%ld\r\n",
                 static_cast<long>(rxStream.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS path=%ld\r\n",
                 static_cast<long>(rxPath.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS path_status=%ld\r\n",
                 static_cast<long>(rxPathStatus.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS open_errors=%lu\r\n",
                 static_cast<unsigned long>(
                     rxOpenErrors.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS read_errors=%lu\r\n",
                 static_cast<unsigned long>(
                     rxReadErrors.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS samples=%lu\r\n",
                 static_cast<unsigned long>(
                     rxSamples.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS blocks=%lu\r\n",
                 static_cast<unsigned long>(
                     rxBlocks.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS audio_min=%d\r\n",
                 static_cast<int>(rxMin.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS audio_max=%d\r\n",
                 static_cast<int>(rxMax.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS audio_rms=%d\r\n",
                 static_cast<int>(rxRms.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS decoded=%lu\r\n",
                 static_cast<unsigned long>(
                     rxDecoded.load(std::memory_order_relaxed)))
        == false)
        return;

    if (emitLine("APRS carrier=%d\r\n",
                 rxCarrier.load(std::memory_order_relaxed) ? 1 : 0)
        == false)
        return;

    if (emitLine("APRS store=%lu\r\n", static_cast<unsigned long>(storeCount))
        == false)
        return;

    if (emitLine("APRS rssi=%ld\r\n", static_cast<long>(rtx_getRssi()))
        == false)
        return;

    if (emitLine("APRS squelch=%d\r\n", squelch ? 1 : 0) == false)
        return;

    if (emitLine("APRS sql_level=%lu\r\n",
                 static_cast<unsigned long>(status->sqlLevel))
        == false)
        return;

    if (emitLine("APRS last_source=%s\r\n", source) == false)
        return;

    if (emitLine("APRS last_info=%s\r\n", info) == false)
        return;

    emitLine("APRS end=1\r\n");
}

/**
 * Execute one received command line.
 *
 * @param line: NUL terminated command line.
 */
static void handleCommand(const char *line)
{
    if (std::strcmp(line, "APRS?") == 0) {
        sendSnapshot();
        return;
    }

    if (std::strcmp(line, "APRSRST") == 0) {
        aprsDebugReset();
        emitLine("APRS rst=1\r\n");
        return;
    }

    if (std::strncmp(line, "APRS", 4) == 0)
        emitLine("APRS err=unknown\r\n");

#ifdef CONFIG_DMR
    if (std::strcmp(line, "DMR?") == 0) {
        sendDmrSnapshot();
        return;
    }

    if (std::strcmp(line, "DMRRST") == 0) {
        dmrEngineResetStats();
        emitLine("DMR rst=1\r\n");
        return;
    }

    if (std::strncmp(line, "DMR", 3) == 0)
        emitLine("DMR err=unknown\r\n");
#endif
}

#ifdef CONFIG_APRS_KISS
/**
 * Clear the KISS frame parser.
 *
 * @param parser: parser to reset.
 */
static void kissParserReset(KissParser *parser)
{
    parser->length = 0U;
    parser->inFrame = false;
    parser->escape = false;
    parser->overflow = false;
}

/**
 * Dispatch a completed KISS frame received from the USB host.
 *
 * Only port 0 data frames are forwarded to the radio transmitter; other KISS
 * commands are accepted and ignored.
 *
 * @param parser: parser holding the completed frame.
 */
static void kissParserFinish(KissParser *parser)
{
    if ((parser->inFrame != false) && (parser->escape == false)
        && (parser->overflow == false) && (parser->length >= 2U)
        && (parser->frame[0] == KISS_CMD_DATA)) {
        (void)aprsKissPushTxFrame(&parser->frame[1], parser->length - 1U);
    }

    parser->length = 0U;
    parser->escape = false;
    parser->overflow = false;
}

/**
 * Feed one byte from the USB host into the KISS frame parser.
 *
 * @param parser: parser state.
 * @param byte: received byte.
 */
static void kissParserFeed(KissParser *parser, const uint8_t byte)
{
    if (byte == KISS_FEND) {
        if (parser->inFrame != false)
            kissParserFinish(parser);

        parser->inFrame = true;
        parser->length = 0U;
        parser->escape = false;
        parser->overflow = false;
        return;
    }

    if (parser->inFrame == false)
        return;

    uint8_t value = byte;

    if (parser->escape != false) {
        parser->escape = false;
        if (value == KISS_TFEND) {
            value = KISS_FEND;
        } else if (value == KISS_TFESC) {
            value = KISS_FESC;
        } else {
            parser->overflow = true;
            return;
        }
    } else if (value == KISS_FESC) {
        parser->escape = true;
        return;
    }

    if (parser->length < KISS_FRAME_BUFFER_SIZE)
        parser->frame[parser->length++] = value;
    else
        parser->overflow = true;
}

/**
 * Send all queued radio frames to the KISS host.
 *
 * Each frame is wrapped in FEND delimiters with the port 0 data command and
 * KISS escape sequences. A failed write drops the frame being sent.
 */
static void kissSendReceivedFrames(void)
{
    size_t length = 0U;

    while (aprsKissPopRxFrame(kissRxFrame, &length) != false) {
        size_t outLength = 0U;
        kissOutBuffer[outLength++] = KISS_FEND;
        kissOutBuffer[outLength++] = KISS_CMD_DATA;

        for (size_t i = 0U; i < length; i++) {
            const uint8_t byte = kissRxFrame[i];

            if ((byte == KISS_FEND) || (byte == KISS_FESC)) {
                kissOutBuffer[outLength++] = KISS_FESC;
                kissOutBuffer[outLength++] = (byte == KISS_FEND) ? KISS_TFEND :
                                                                   KISS_TFESC;
            } else {
                kissOutBuffer[outLength++] = byte;
            }
        }

        kissOutBuffer[outLength++] = KISS_FEND;

        if (writeAll(reinterpret_cast<const char *>(kissOutBuffer), outLength)
            == false)
            return;
    }
}
#endif

/**
 * APRS USB debug thread.
 */
static void *debugThreadEntry(void *arg)
{
    (void)arg;

    char line[DEBUG_COMMAND_LEN];
    size_t lineLength = 0;
    bool overflow = false;
    uint8_t buffer[VCOM_PACKET_SIZE];
#ifdef CONFIG_APRS_KISS
    bool kissMode = false;

    kissParserReset(&kissParser);
#endif

    while (true) {
#ifdef CONFIG_APRS_KISS
        const bool wantKiss = (state.settings.aprsKissEnabled != 0U);

        if (wantKiss != kissMode) {
            kissMode = wantKiss;
            aprsKissPortSetActive(kissMode);
            kissParserReset(&kissParser);
            lineLength = 0U;
            overflow = false;
        }

        if (kissMode != false) {
            const ssize_t received = vcom_readBlock(buffer, sizeof(buffer));

            if (received > 0) {
                for (ssize_t i = 0; i < received; i++)
                    kissParserFeed(&kissParser, buffer[i]);
            }

            kissSendReceivedFrames();
            sleepFor(0, DEBUG_POLL_MS);
            continue;
        }
#endif

        const ssize_t received = vcom_readBlock(buffer, sizeof(buffer));

        for (ssize_t i = 0; i < received; i++) {
            const char c = static_cast<char>(buffer[i]);

            if ((c == '\r') || (c == '\n')) {
                if ((overflow == false) && (lineLength > 0)) {
                    line[lineLength] = '\0';
                    handleCommand(line);
                }
                lineLength = 0;
                overflow = false;
            } else if ((c >= 32) && (c <= 126)) {
                if (lineLength < (sizeof(line) - 1))
                    line[lineLength++] = c;
                else
                    overflow = true;
            } else {
                lineLength = 0;
                overflow = false;
            }
        }

        sleepFor(0, DEBUG_POLL_MS);
    }

    return nullptr;
}

void aprsDebugInit(void)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, DEBUG_THREAD_STACK);

#ifdef _MIOSIX
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_LOW;
    pthread_attr_setschedparam(&attr, &param);
#endif

    pthread_t thread;
    pthread_create(&thread, &attr, debugThreadEntry, nullptr);
    pthread_attr_destroy(&attr);
}

void aprsDebugPublishRxThread(const bool started)
{
    rxThreadStarted.store(started, std::memory_order_relaxed);
}

void aprsDebugPublishRxWant(const bool want)
{
    rxWant.store(want, std::memory_order_relaxed);
}

void aprsDebugPublishRxStream(const int32_t stream, const int32_t path,
                              const int32_t pathStatus)
{
    rxStream.store(stream, std::memory_order_relaxed);
    rxPath.store(path, std::memory_order_relaxed);
    rxPathStatus.store(pathStatus, std::memory_order_relaxed);

    if (stream < 0)
        rxCarrier.store(false, std::memory_order_relaxed);
}

void aprsDebugPublishRxOpenError(void)
{
    rxOpenErrors.fetch_add(1, std::memory_order_relaxed);
}

void aprsDebugPublishRxReadError(void)
{
    rxReadErrors.fetch_add(1, std::memory_order_relaxed);
}

void aprsDebugPublishRxBlock(const uint32_t samples, const int16_t min,
                             const int16_t max, const int16_t rms,
                             const bool carrier)
{
    rxSamples.fetch_add(samples, std::memory_order_relaxed);
    rxBlocks.fetch_add(1, std::memory_order_relaxed);
    rxMin.store(min, std::memory_order_relaxed);
    rxMax.store(max, std::memory_order_relaxed);
    rxRms.store(rms, std::memory_order_relaxed);
    rxCarrier.store(carrier, std::memory_order_relaxed);
}

void aprsDebugPublishRxPacket(void)
{
    rxDecoded.fetch_add(1, std::memory_order_relaxed);
}

void aprsDebugReset(void)
{
    aprsRxStoreClear();

    rxOpenErrors.store(0, std::memory_order_relaxed);
    rxReadErrors.store(0, std::memory_order_relaxed);
    rxSamples.store(0, std::memory_order_relaxed);
    rxBlocks.store(0, std::memory_order_relaxed);
    rxMin.store(0, std::memory_order_relaxed);
    rxMax.store(0, std::memory_order_relaxed);
    rxRms.store(0, std::memory_order_relaxed);
    rxDecoded.store(0, std::memory_order_relaxed);
    rxCarrier.store(false, std::memory_order_relaxed);
}

#endif
