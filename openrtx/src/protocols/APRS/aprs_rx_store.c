/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/APRS/aprs_rx_store.h"
#include <pthread.h>
#include <string.h>

static struct aprsRxRecord records[APRS_RX_STORE_SIZE];
static uint8_t  count = 0;
static uint8_t  oldest = 0;
static pthread_mutex_t storeMutex = PTHREAD_MUTEX_INITIALIZER;

void aprsRxStorePush(const struct aprsRxRecord *record)
{
    if (record == NULL)
        return;

    pthread_mutex_lock(&storeMutex);

    if (count < APRS_RX_STORE_SIZE)
    {
        const uint8_t slot = (oldest + count) % APRS_RX_STORE_SIZE;
        records[slot] = *record;
        records[slot].source[APRS_RX_SOURCE_LEN - 1] = '\0';
        records[slot].info[APRS_RX_INFO_LEN - 1] = '\0';
        count++;
    }
    else
    {
        records[oldest] = *record;
        records[oldest].source[APRS_RX_SOURCE_LEN - 1] = '\0';
        records[oldest].info[APRS_RX_INFO_LEN - 1] = '\0';
        oldest = (uint8_t) ((oldest + 1) % APRS_RX_STORE_SIZE);
    }

    pthread_mutex_unlock(&storeMutex);
}

uint8_t aprsRxStoreCount(void)
{
    uint8_t ret;

    pthread_mutex_lock(&storeMutex);
    ret = count;
    pthread_mutex_unlock(&storeMutex);

    return ret;
}

bool aprsRxStoreGet(const uint8_t index, struct aprsRxRecord *record)
{
    if ((record == NULL) || (index >= APRS_RX_STORE_SIZE))
        return false;

    pthread_mutex_lock(&storeMutex);

    if (index >= count)
    {
        pthread_mutex_unlock(&storeMutex);
        return false;
    }

    const uint8_t slot =
        (uint8_t) ((oldest + count - 1 - index) % APRS_RX_STORE_SIZE);
    *record = records[slot];
    pthread_mutex_unlock(&storeMutex);

    return true;
}

void aprsRxStoreClear(void)
{
    pthread_mutex_lock(&storeMutex);
    count = 0;
    oldest = 0;
    pthread_mutex_unlock(&storeMutex);
}
