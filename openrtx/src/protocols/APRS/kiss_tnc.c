/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/kiss_tnc.h"
#include <pthread.h>
#include <string.h>

/** Number of frames buffered in each direction. */
#define APRS_KISS_QUEUE_DEPTH 2U

/**
 * Fixed-size frame ring used in one direction of the KISS bridge.
 */
struct kissQueue {
    uint8_t frames[APRS_KISS_QUEUE_DEPTH][APRS_KISS_MAX_FRAME];
    size_t lengths[APRS_KISS_QUEUE_DEPTH];
    size_t read;  ///< Index of the oldest frame.
    size_t write; ///< Index of the next free slot.
    size_t count; ///< Number of queued frames.
};

static struct kissQueue txQueue;
static struct kissQueue rxQueue;
static bool active;
static pthread_mutex_t kissMutex = PTHREAD_MUTEX_INITIALIZER;

/**
 * Drop all frames from a queue.
 *
 * @param queue: queue to clear.
 */
static void queueClear(struct kissQueue *queue)
{
    queue->read = 0U;
    queue->write = 0U;
    queue->count = 0U;
}

/**
 * Append one frame to a queue.
 *
 * @param queue: destination queue.
 * @param frame: frame bytes.
 * @param len: number of frame bytes.
 * @return true if the frame was appended, false if the queue is full.
 */
static bool queuePush(struct kissQueue *queue, const uint8_t *frame,
                      const size_t len)
{
    if ((frame == NULL) || (len == 0U) || (len > APRS_KISS_MAX_FRAME)
        || (queue->count >= APRS_KISS_QUEUE_DEPTH))
        return false;

    memcpy(queue->frames[queue->write], frame, len);
    queue->lengths[queue->write] = len;
    queue->write = (queue->write + 1U) % APRS_KISS_QUEUE_DEPTH;
    queue->count++;
    return true;
}

/**
 * Remove the oldest frame from a queue.
 *
 * @param queue: source queue.
 * @param frame: destination buffer of at least APRS_KISS_MAX_FRAME bytes.
 * @param len: receives the number of bytes copied.
 * @return true if a frame was copied, false if the queue is empty.
 */
static bool queuePop(struct kissQueue *queue, uint8_t *frame, size_t *len)
{
    if ((frame == NULL) || (len == NULL) || (queue->count == 0U))
        return false;

    *len = queue->lengths[queue->read];
    memcpy(frame, queue->frames[queue->read], *len);
    queue->read = (queue->read + 1U) % APRS_KISS_QUEUE_DEPTH;
    queue->count--;
    return true;
}

void aprsKissPortSetActive(const bool activeState)
{
    pthread_mutex_lock(&kissMutex);
    active = activeState;
    queueClear(&txQueue);
    queueClear(&rxQueue);
    pthread_mutex_unlock(&kissMutex);
}

bool aprsKissPortActive(void)
{
    bool ret;

    pthread_mutex_lock(&kissMutex);
    ret = active;
    pthread_mutex_unlock(&kissMutex);
    return ret;
}

bool aprsKissPushTxFrame(const uint8_t *frame, const size_t len)
{
    bool ret = false;

    pthread_mutex_lock(&kissMutex);
    if (active)
        ret = queuePush(&txQueue, frame, len);
    pthread_mutex_unlock(&kissMutex);
    return ret;
}

bool aprsKissPopTxFrame(uint8_t *frame, size_t *len)
{
    bool ret = false;

    pthread_mutex_lock(&kissMutex);
    if (active)
        ret = queuePop(&txQueue, frame, len);
    pthread_mutex_unlock(&kissMutex);
    return ret;
}

bool aprsKissPushRxFrame(const uint8_t *frame, const size_t len)
{
    bool ret = false;

    pthread_mutex_lock(&kissMutex);
    if (active)
        ret = queuePush(&rxQueue, frame, len);
    pthread_mutex_unlock(&kissMutex);
    return ret;
}

bool aprsKissPopRxFrame(uint8_t *frame, size_t *len)
{
    bool ret = false;

    pthread_mutex_lock(&kissMutex);
    if (active)
        ret = queuePop(&rxQueue, frame, len);
    pthread_mutex_unlock(&kissMutex);
    return ret;
}
