/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE
#include "carplay_linux.h"
#include "airplay_pairing_store.h"
#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>

typedef enum
{
    AIRPLAY_RECORD,
    USB_RECORD,
    BLUEZ_RECORD
} record_kind;
typedef struct
{
    record_kind kind;
    uint64_t token;
    char identifier[128], label[56];
    size_t size;
} pairing_record;

/* The exclusive HMI sees only display labels and snapshot tokens. The
 * receiver loop owns the snapshot, including async BlueZ completions. */
static struct
{
    pairing_record records[28];
    size_t count;
    unsigned generation;
    bool busy, partial, failed;
    bool removing;
} snapshot;

void demo_pairings_reset(void)
{
    unsigned generation = snapshot.generation + 1;
    memset(&snapshot, 0, sizeof(snapshot));
    snapshot.generation = generation;
}

static void add_record(record_kind kind, const void *id, size_t size, const char *prefix, const char *label)
{
    if (snapshot.count == sizeof(snapshot.records) / sizeof(snapshot.records[0]) || size >= sizeof(snapshot.records[0].identifier))
    {
        snapshot.partial = true;
        return;
    }
    pairing_record *record = &snapshot.records[snapshot.count++];
    record->token = ((uint64_t)snapshot.generation << 32) | snapshot.count;
    record->kind = kind;
    memcpy(record->identifier, id, size);
    record->size = size;
    size_t length = strlen(label);
    snprintf(record->label, sizeof(record->label), "%s  %.40s", prefix, label + (length > 40 ? length - 40 : 0));
}

#ifdef CARPLAY_BLUEZ
void demo_bond_found(unsigned generation, const char *path, const char *address)
{
    if (generation == snapshot.generation)
        add_record(BLUEZ_RECORD, path, strlen(path), "Bluetooth", address);
}

void demo_bonds_done(unsigned generation, bool ok)
{
    if (generation != snapshot.generation)
        return;
    snapshot.busy = false;
    if (!snapshot.removing)
        snapshot.partial |= !ok;
    else if (!ok)
        snapshot.failed = true;
}
#endif

#ifdef CARPLAY_USB
static void read_usb(const char *directory)
{
    DIR *dir = opendir(directory);
    if (!dir)
    {
        snapshot.partial = true;
        return;
    }
    struct dirent *entry;
    while ((entry = readdir(dir)))
    {
        const char *name = entry->d_name;
        if (strncmp(name, "usb-", 4))
            continue;
        size_t length = strspn(name + 4, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-");
        struct stat st;
        if (!length || length >= 96 || strcmp(name + 4 + length, ".pair") ||
            fstatat(dirfd(dir), name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode))
            continue;
        char serial[96];
        memcpy(serial, name + 4, length);
        serial[length] = 0;
        add_record(USB_RECORD, name, strlen(name), "USB", serial);
    }
    closedir(dir);
}
#endif

static void refresh_records(const demo_options_t *options)
{
    (void)options;
    demo_pairings_reset();
    size_t count = 0;
    snapshot.partial = airplay_pairing_store_count(&count) != RTCP_OK;
    for (size_t i = 0; i < count; ++i)
    {
        uint8_t id[AIRPLAY_PAIRING_STORE_MAX_IDENTIFIER_BYTES];
        char label[sizeof(id) + 1];
        size_t length;
        if (airplay_pairing_store_identifier(i, id, &length) != RTCP_OK)
        {
            snapshot.partial = true;
            continue;
        }
        for (size_t j = 0; j < length; ++j)
            label[j] = id[j] >= 32 && id[j] < 127 ? (char)id[j] : '?';
        label[length] = 0;
        add_record(AIRPLAY_RECORD, id, length, "AirPlay", label);
    }
#ifdef CARPLAY_USB
    read_usb(options->directory);
#endif
#ifdef CARPLAY_BLUEZ
    if (options->wireless)
    {
        snapshot.busy = demo_wireless_records(NULL, snapshot.generation);
        snapshot.partial |= !snapshot.busy;
    }
#endif
}

int demo_pairings(const demo_options_t *options, bool refresh, char *reply, size_t capacity)
{
    if (capacity < 6)
        return RTCP_ENOMEM;
    if (refresh && !snapshot.busy)
        refresh_records(options);
    if (snapshot.busy)
    {
        snprintf(reply, capacity, "BUSY");
        return RTCP_OK;
    }
    if (snapshot.failed)
        return RTCP_EIO;
    size_t used = snprintf(reply, capacity, "%s ", snapshot.partial ? "MORE" : "LIST");
    for (size_t i = 0; i < snapshot.count; ++i)
    {
        pairing_record *record = &snapshot.records[i];
        if (!record->token)
            continue;
        int length = snprintf(reply + used, capacity - used, "%" PRIu64 " %s\n", record->token, record->label);
        if (length < 0 || (size_t)length >= capacity - used)
        {
            reply[used] = 0;
            memcpy(reply, "MORE", 4);
            break;
        }
        used += length;
    }
    return RTCP_OK;
}

int demo_forget(const demo_options_t *options, uint64_t token)
{
    (void)options;
    unsigned index = (unsigned)token - 1;
    if (snapshot.busy || snapshot.failed || index >= snapshot.count || snapshot.records[index].token != token)
        return RTCP_ESTATE;
    pairing_record *record = &snapshot.records[index];
    int result = RTCP_ENOTSUP;
    if (record->kind == AIRPLAY_RECORD)
        result = airplay_pairing_store_remove((uint8_t *)record->identifier, record->size);
#ifdef CARPLAY_USB
    if (record->kind == USB_RECORD)
    {
        DIR *dir = opendir(options->directory);
        if (!dir)
            return RTCP_EIO;
        result = demo_wired_forget(dirfd(dir), record->identifier);
        closedir(dir);
    }
#endif
#ifdef CARPLAY_BLUEZ
    if (record->kind == BLUEZ_RECORD)
    {
        snapshot.busy = demo_wireless_records(record->identifier, snapshot.generation);
        result = snapshot.busy ? RTCP_OK : RTCP_ESTATE;
    }
#endif
    if (result == RTCP_OK)
    {
        snapshot.removing = true;
        record->token = 0;
    }
    return result;
}
