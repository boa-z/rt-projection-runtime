/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "gnss_demo.h"
#include "iap2_session.h"

typedef struct
{
    carplay_gnss_status_t status;
    uint64_t next_ms, start_ms;
    unsigned revision;
} carplay_gnss_sender_t;

static inline void carplay_gnss_send(carplay_gnss_sender_t *sender, iap2_session_t *session, uint64_t now)
{
    unsigned requested = iap2_session_location_requested(session);
    if (requested != sender->status.requested)
    {
        sender->status.requested = requested;
        sender->next_ms = now;
        carplay_gnss_publish_status(&sender->status);
    }
    carplay_gnss_config_t gnss;
    if (!requested || now < sender->next_ms || !carplay_gnss_get_config(&gnss) || !gnss.enabled)
        return;

    sender->next_ms = now + 1000U;
    if (sender->revision != gnss.revision)
    {
        sender->revision = gnss.revision;
        sender->start_ms = now;
    }
    carplay_gnss_fix_t fix = carplay_gnss_sample(&gnss, now - sender->start_ms);
    sender->status.motion = fix.motion;
    if (requested & RTCP_LOCATION_PASCD)
    {
        uint32_t speed = fix.motion == CARPLAY_GNSS_MOVING ? (gnss.speed_kmh * 2500U + 4U) / 9U : 0U;
        rtcp_vehicle_gear_t gear = fix.motion == CARPLAY_GNSS_MOVING ? RTCP_GEAR_DRIVE : RTCP_GEAR_PARK;
        if (iap2_session_send_vehicle_speed(session, now, gear, speed, now))
            ++sender->status.pascd_queued;
        else
            ++sender->status.failed;
    }
    time_t seconds = time(NULL);
    sender->status.fixture_clock = seconds < (time_t)1577836800;
    if (sender->status.fixture_clock)
        seconds = (time_t)(1767225600U + now / 1000U % 86400U);
    struct tm utc;
    if (!gmtime_r(&seconds, &utc))
    {
        carplay_gnss_publish_status(&sender->status);
        return;
    }
    char sentence[RTCP_LOCATION_NMEA_MAX + 1U];
    const unsigned kinds[] = { RTCP_LOCATION_GGA, RTCP_LOCATION_RMC };
    unsigned *queued[] = { &sender->status.gga_queued, &sender->status.rmc_queued };
    for (size_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); ++index)
    {
        if (!(requested & kinds[index]))
            continue;
        size_t length = carplay_gnss_sentence(&fix, kinds[index], &utc, sentence);
        if (length && iap2_session_send_location(session, sentence, length, now))
            ++*queued[index];
        else
            ++sender->status.failed;
    }
    carplay_gnss_publish_status(&sender->status);
}
