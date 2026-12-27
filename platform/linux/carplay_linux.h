/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "linux_demo.h"
#include "airplay_ed25519.h"
#include "iap2_session.h"
#include "phone_track.h"
#include "rtcp/mfi.h"
#include "rtcp/receiver.h"

typedef struct
{
    airplay_ed25519_keypair_t keys;
    char device_id[18];
    char public_key[65];
    char store[256];
} demo_identity_t;

typedef struct
{
    char interface[IF_NAMESIZE];
    char address[64];
    uint64_t generation;
    uint16_t port;
    bool transport;
    bool event;
} demo_endpoint_t;

typedef struct
{
    bool subscribed;
    size_t length;
    char sentence[RTCP_LOCATION_NMEA_MAX];
} demo_gnss_stream_t;

bool demo_wireless_records(const char *device, unsigned generation);
void demo_bond_found(unsigned generation, const char *path, const char *address);
void demo_bonds_done(unsigned generation, bool ok);
int demo_wired_forget(int directory, const char *name);
int demo_pairings(const demo_options_t *options, bool refresh, char *reply, size_t capacity);
int demo_forget(const demo_options_t *options, uint64_t token);
void demo_pairings_reset(void);
int demo_identity_open(demo_identity_t *identity, const char *directory,
                       rtcp_pairing_provider_t *pairing);
int demo_mfi_open(const demo_options_t *options, demo_mfi_t **out);
const rtcp_mfi_provider_t *demo_mfi_provider(const demo_mfi_t *mfi);
void demo_mfi_close(demo_mfi_t *mfi);
void demo_device_time(const rtcp_device_time_t *update, void *context);
void demo_details(char *reply, size_t capacity, uint64_t session);
bool demo_send_cover(int fd, uint32_t revision);
void demo_track_reset(void);
void demo_iap2_track_update(const rtcp_now_playing_details_t *update, void *context);
void demo_track_update(const rtcp_now_playing_details_t *update, void *context);
void demo_phone_update(const rtcp_phone_status_t *update, void *context);
void demo_maneuver(const rtcp_route_maneuver_t *update, void *context);
void demo_lanes(const rtcp_lane_guidance_t *update, void *context);
void demo_route_update(const rtcp_route_details_t *update, void *context);
void demo_phone_snapshot(carplay_phone_track_t *track, demo_phone_status_t *phone, demo_route_t *route);
bool demo_gnss_open(const char *device);
void demo_gnss_close(void);
bool demo_gnss_available(void);
void demo_gnss_tick(demo_gnss_stream_t *stream, iap2_session_t *session, uint64_t now);

#ifdef CARPLAY_USB
int demo_wired_start(const demo_options_t *options, const demo_identity_t *identity);
void demo_wired_stop(void);
void demo_wired_snapshot(demo_endpoint_t *endpoint);
void demo_wired_reconnect(uint64_t generation);
void demo_wired_publish(uint64_t generation, uint16_t port, const rtcp_receiver_state_t *state);
#endif
#ifdef CARPLAY_BLUEZ
int demo_wireless_configure(const demo_options_t *options, const demo_identity_t *identity);
void demo_wireless_step(rtcp_receiver_t *receiver, const char *ip, bool active);
bool demo_wireless_connecting(void);
void demo_wireless_backend(rtcp_iap2_backend_t *backend);
void demo_wireless_close(void);
int demo_wireless_passkey(void);
uint64_t demo_wireless_pairing_id(void);
void demo_wireless_set_pairing_client(bool available);
void demo_wireless_confirm(bool accept);
void demo_wireless_discoverable(void);
#endif
#ifdef CARPLAY_ALSA
void demo_audio_open(const demo_options_t *options, rtcp_media_backend_t *media,
                     bool *playback, bool *capture);
void demo_audio_close(void);
void demo_audio_transport(bool wireless);
void demo_audio_report(rtcp_receiver_t *receiver, const char *interface);
#endif
