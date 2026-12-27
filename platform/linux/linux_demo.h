#ifndef CARPLAY_LINUX_DEMO_H
#define CARPLAY_LINUX_DEMO_H

#include <stdbool.h>
#include <stdint.h>
#include <signal.h>
#include <net/if.h>
#include <stddef.h>
#include "projection/status.h"
#include "projection/display.h"
#include "projection_track.h"
#include "projection_phone.h"

typedef struct
{
    char road[129], destination[129], distance[65];
} demo_route_t;

typedef enum
{
    DEMO_MFI_DEFAULT,
    DEMO_MFI_HARDWARE,
    DEMO_MFI_SOFTWARE,
    DEMO_MFI_AUTO,
} demo_mfi_mode_t;

typedef struct demo_mfi demo_mfi_t;

#define DEMO_PAIR_ROWS 2048

typedef struct
{
    void (*key)(unsigned action, void *context);
    int (*pairings)(bool refresh, char *rows, void *context);
    bool (*forget)(uint64_t token, void *context);
    void (*pair)(void *context);
    void (*confirm)(bool accept, void *context);
    void (*volume)(unsigned percent, void *context);
    void (*mute)(bool muted, void *context);
    void *context;
} demo_launcher_controls_t;

typedef struct
{
    const char *directory;
    const char *interface;
    unsigned aa_channel;
    bool aa_pair;
    bool aa_pair_display;
    bool managed_launcher;
    bool aa_listen, aa_hfp;
    bool aa_discovery_info;
    const char *ap_config;
    const char *adapter;
    const char *framebuffer;
    const char *touch;
    const char *i2c;
    const char *mfi_cert;
    const char *mfi_key;
    demo_mfi_mode_t mfi_mode;
    uint8_t mfi_protocol;
    const demo_mfi_t *mfi;
    const char *gnss;
    const char *playback;
    const char *capture;
    uint16_t width;
    uint16_t height;
    uint8_t fps;
    uint8_t touch_limit;
    bool fps_override;
    uint16_t port;
    bool wired;
    bool wireless;
    bool headless;
} demo_options_t;

extern volatile sig_atomic_t demo_stop;
int demo_load_credential(const char *path, uint8_t *buffer, size_t capacity, size_t *length, bool private_file);
#ifdef PROJECTION_ANDROIDAUTO
#include "rtaa/tls.h"
#ifdef ANDROID_AUTO_WIRELESS
int demo_aa_bootstrap(const demo_options_t *options);
#endif
int demo_androidauto_receive(unsigned port, const char *route, const char *cert, const char *key,
                             const char *ca, const char *hostname, rtaa_tls_trust_policy trust_policy,
                             const char *peer_sha256, bool dashboard, bool display,
                             demo_options_t *options, bool mic_status_first);
#ifdef CARPLAY_USB
#include "rtaa/core.h"
int demo_androidauto_usb_open(const char *route, rtaa_transport *transport, int *recovery);
#endif
#endif
void demo_boot_mark(const char *stage);
#ifdef CARPLAY_ALSA
#ifdef PROJECTION_ANDROIDAUTO
#include "projection/audio.h"
bool projection_pcm_open(const char *name);
void projection_pcm_close(void);
void projection_pcm_mute(bool muted);
void projection_pcm_stop_lane(unsigned slot);
bool projection_pcm_queue(const projection_pcm_format_t *format, const uint8_t *bytes, size_t size,
                          const volatile sig_atomic_t *stop);
bool demo_pcm_mic_open(const char *name);
bool demo_pcm_mic_active(bool open);
int demo_pcm_mic_next(const uint8_t **bytes, uint64_t *timestamp);
void demo_pcm_mic_consume(void);
void demo_pcm_mic_close(void);
#endif

void demo_audio_set_local_volume(unsigned percent);
void demo_audio_set_mic_muted(bool muted);
#endif
#ifdef PROJECTION_LOCAL_VIDEO
#include "projection/linux_video.h"
int demo_video_close(void);
int demo_video_open(const demo_options_t *options);
#endif
#ifdef CARPLAY_LVGL
#include "projection/session.h"
typedef struct
{
    int (*set_projection)(bool enabled, void *context);
    void (*request_keyframe)(void *context);
    void (*send_touch)(const projection_touch_contact_t *contacts, void *context);
    int (*set_appearance)(projection_appearance_t appearance, void *context);
    void *context;
    uint16_t touch_width, touch_height;
    unsigned touch_limit;
} demo_launcher_commands_t;

typedef struct
{
    projection_session_state_t receiver;
    projection_focus_t projection_owner;
    uint32_t stream_generation;
    uint64_t receiver_generation;
    bool wired;
    bool projection_visible;
    bool androidauto, session_ready;
    const projection_track_t *track;
    const demo_phone_status_t *phone;
    const demo_route_t *route;
    int passkey;
    const char *pair_prompt;
} demo_launcher_snapshot_t;

int demo_launcher_open(demo_options_t *options, const demo_launcher_controls_t *controls);
unsigned demo_launcher_touch_limit(void);
bool demo_launcher_show_local(void *context);
void demo_launcher_sync_audio(void);
void demo_launcher_set_video_ready(bool ready);
bool demo_launcher_projected(void);
uint16_t demo_launcher_projection_width(void);
void demo_launcher_apply_layout(void);
void demo_launcher_step(const demo_launcher_commands_t *commands,
                        const demo_launcher_snapshot_t *snapshot);
void demo_launcher_close(void);
#endif

#endif
