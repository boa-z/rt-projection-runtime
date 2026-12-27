#include "carplay_linux.h"

#include "carplay_client.h"
#include "projection_clock.h"
#include "gnss_demo.h"
#include <inttypes.h>
#include <string.h>
#include <sys/socket.h>
#include <pthread.h>
#include <stdio.h>

static pthread_mutex_t metadata_lock = PTHREAD_MUTEX_INITIALIZER;
static carplay_phone_track_t current_track;
static demo_phone_status_t current_phone;
static demo_route_t current_route;
typedef struct
{
    bool valid;
    uint16_t index;
    char instruction[129], distance[65];
} maneuver_t;
static struct
{
    maneuver_t cache[8];
    unsigned next, count;
    uint16_t order[3], lane_index, payload_index;
    bool indexed, hidden;
    char lanes[9], remaining[65];
} guidance;

static void copy_field(char *target, size_t capacity, const char *source)
{
    if (!source)
        return;
    size_t length = strlen(source);
    if (length >= capacity)
    {
        length = capacity - 1;
        while (length && ((unsigned char)source[length] & 0xc0) == 0x80)
            --length;
    }
    for (size_t i = 0; i < length; ++i)
        target[i] = (unsigned char)source[i] < 32 ? ' ' : source[i];
    target[length] = 0;
}

static maneuver_t *find_turn(uint16_t index)
{
    for (size_t i = 0; i < sizeof(guidance.cache) / sizeof(guidance.cache[0]); ++i)
        if (guidance.cache[i].valid && guidance.cache[i].index == index)
            return &guidance.cache[i];
    return NULL;
}

void demo_maneuver(const rtcp_route_maneuver_t *update, void *context)
{
    (void)context;
    pthread_mutex_lock(&metadata_lock);
    maneuver_t *turn = find_turn(update->index);
    if (!turn)
    {
        turn = &guidance.cache[guidance.next++ % 8];
        *turn = (maneuver_t){ .valid = true, .index = update->index };
    }
    copy_field(turn->instruction, sizeof(turn->instruction), update->description ? update->description : update->road_after);
    copy_field(turn->distance, sizeof(turn->distance), update->distance);
    pthread_mutex_unlock(&metadata_lock);
}

void demo_lanes(const rtcp_lane_guidance_t *update, void *context)
{
    (void)context;
    if (!update->lanes)
        return;
    pthread_mutex_lock(&metadata_lock);
    guidance.payload_index = update->index;
    size_t count = update->lane_count < 8 ? update->lane_count : 8;
    for (size_t i = 0; i < count; ++i)
    {
        const rtcp_lane_t *lane = &update->lanes[i];
        int angle = lane->has_highlight_angle ? lane->highlight_angle : lane->angle_count ? lane->angles[0]
                                                                                          : 0;
        const char *directions = lane->has_highlight_angle ? "LUR" : "lur";
        guidance.lanes[i] = directions[angle < -15 ? 0 : angle > 15 ? 2
                                                                    : 1];
    }
    guidance.lanes[count] = 0;
    pthread_mutex_unlock(&metadata_lock);
}
static rtcp_device_time_t phone_time;
static uint64_t received_ms;
typedef struct
{
    carplay_phone_track_t track;
    uint8_t artwork[CP_COVER_MAX];
    size_t size;
} media_source_t;

static media_source_t airplay, iap2;
static uint32_t artwork_revision;

void demo_device_time(const rtcp_device_time_t *update, void *context)
{
    (void)context;
    pthread_mutex_lock(&metadata_lock);
    if (!update)
        phone_time = (rtcp_device_time_t){ 0 };
    else
    {
        if (update->has_unix_seconds && update->unix_seconds >= 1577836800 && update->unix_seconds < 4102444800LL)
        {
            phone_time.unix_seconds = update->unix_seconds;
            received_ms = projection_now_ms();
        }
        if (update->has_time_zone_offset)
        {
            phone_time.has_time_zone_offset = true;
            phone_time.time_zone_offset_minutes = update->time_zone_offset_minutes;
        }
        if (update->has_daylight_saving_offset)
            phone_time.daylight_saving_offset_minutes = update->daylight_saving_offset_minutes;
    }
    pthread_mutex_unlock(&metadata_lock);
}

bool demo_send_cover(int fd, uint32_t revision)
{
    pthread_mutex_lock(&metadata_lock);
    const media_source_t *source = revision == airplay.track.artwork_revision ? &airplay : &iap2;
    size_t size = revision && revision == current_track.artwork_revision && revision == source->track.artwork_revision ? source->size : 0;
    ssize_t written = size ? send(fd, source->artwork, size, MSG_NOSIGNAL | MSG_DONTWAIT) : -1;
    pthread_mutex_unlock(&metadata_lock);
    return written > 0 && (size_t)written == size;
}

void demo_details(char *reply, size_t capacity, uint64_t session)
{
    carplay_gnss_config_t config = { 0 };
    carplay_gnss_status_t status;
    carplay_gnss_get_config(&config);
    carplay_gnss_get_status(&status);
    pthread_mutex_lock(&metadata_lock);
    projection_track_t track = current_track;
    char turns[3][200] = { 0 }, remaining[65], lanes[9] = "";
    memcpy(remaining, guidance.remaining, sizeof(remaining));
    if (!guidance.hidden && (!guidance.indexed || guidance.payload_index == guidance.lane_index))
        memcpy(lanes, guidance.lanes, sizeof(lanes));
    for (unsigned row = 0; row < guidance.count; ++row)
    {
        maneuver_t *turn = find_turn(guidance.order[row]);
        if (turn)
            snprintf(turns[row], sizeof(turns[row]), "%s%s%s", turn->instruction,
                     turn->distance[0] ? " / " : "", turn->distance);
    }
    int64_t utc = phone_time.unix_seconds;
    if (utc)
        utc += (projection_now_ms() - received_ms) / 1000;
    int zone = phone_time.time_zone_offset_minutes + phone_time.daylight_saving_offset_minutes;
    bool valid_zone = phone_time.has_time_zone_offset && zone >= -720 && zone <= 840;
    pthread_mutex_unlock(&metadata_lock);
    for (char *p = track.album; *p; ++p)
        if ((unsigned char)*p < 32)
            *p = ' ';
    snprintf(reply, capacity, "DETAILS 1 %" PRIu64 " %" PRId64 " %d %u %u %u %u %u %u %u %u %u %u %u %u %u %u %d %d %d %d\n%s\n%s\n%s\n%s\n%s\n%s",
             session, utc, valid_zone ? zone : 0, valid_zone, track.has_playing, track.has_duration, track.has_elapsed,
             track.duration_ms, track.elapsed_ms, track.artwork_revision, config.enabled ? 1U + config.moving : 0U,
             config.speed_kmh, status.advertised, status.requested, status.motion,
             status.gga_queued + status.rmc_queued + status.pascd_queued, status.failed,
             config.latitude, config.longitude, config.end_latitude, config.end_longitude, track.album, remaining, turns[0], turns[1], turns[2], lanes);
}

/* AirPlay and iAP2 invalidate independently. A transfer ID belongs to the
 * iAP2 source even when a subsequent metadata delta omits that field. */
static void merge_track(void)
{
    current_track = airplay.track;
    const carplay_phone_track_t *other = &iap2.track;
    if (!current_track.title[0] && other->title[0])
    {
        current_track = *other;
        return;
    }
    if (strcmp(current_track.title, other->title) ||
        (current_track.artist[0] && other->artist[0] && strcmp(current_track.artist, other->artist)))
        return;
    if (!current_track.artwork_revision)
        current_track.artwork_revision = other->artwork_revision;
    if (!current_track.artist[0])
        strcpy(current_track.artist, other->artist);
    if (!current_track.album[0])
        strcpy(current_track.album, other->album);
    if (!current_track.has_playing && other->has_playing)
    {
        current_track.has_playing = true;
        current_track.playing = other->playing;
    }
    if (!current_track.has_duration && other->has_duration)
    {
        current_track.has_duration = true;
        current_track.duration_ms = other->duration_ms;
    }
    if (!current_track.has_elapsed && other->has_elapsed)
    {
        current_track.has_elapsed = true;
        current_track.elapsed_ms = other->elapsed_ms;
    }
}

static void update_track(media_source_t *source, const rtcp_now_playing_details_t *update)
{
    pthread_mutex_lock(&metadata_lock);
    carplay_phone_track_update(&source->track, update, source == &iap2);
    if (update->has_artwork && !update->invalidated)
    {
        size_t size = update->artwork_length;
        if (!size)
            source->track.artwork_revision = 0;
        else if (update->artwork && size <= sizeof(source->artwork) &&
                 (!source->track.artwork_revision || source->size != size || memcmp(source->artwork, update->artwork, size)))
        {
            memcpy(source->artwork, update->artwork, size);
            source->size = size;
            if (!++artwork_revision)
                ++artwork_revision;
            source->track.artwork_revision = artwork_revision;
        }
    }
    merge_track();
    pthread_mutex_unlock(&metadata_lock);
}

void demo_track_reset(void)
{
    pthread_mutex_lock(&metadata_lock);
    current_track = airplay.track = iap2.track = (carplay_phone_track_t){ 0 };
    airplay.size = iap2.size = 0;
    pthread_mutex_unlock(&metadata_lock);
}

void demo_track_update(const rtcp_now_playing_details_t *update, void *context)
{
    (void)context;
    update_track(&airplay, update);
}

void demo_iap2_track_update(const rtcp_now_playing_details_t *update, void *context)
{
    (void)context;
    update_track(&iap2, update);
}

void demo_phone_update(const rtcp_phone_status_t *update, void *context)
{
    (void)context;
    pthread_mutex_lock(&metadata_lock);
    switch (update->kind)
    {
    case RTCP_PHONE_STATUS_INVALIDATED:
        current_phone = (demo_phone_status_t){ 0 };
        break;
    case RTCP_PHONE_STATUS_POWER:
        if (update->data.power.has_battery_level)
        {
            current_phone.battery = update->data.power.battery_level;
            current_phone.has_battery = current_phone.battery <= 100;
        }
        if (update->data.power.has_charging_state)
        {
            current_phone.has_charging = true;
            current_phone.charging = update->data.power.charging_state;
        }
        break;
    case RTCP_PHONE_STATUS_CELLULAR:
        if (update->data.cellular.carrier)
            snprintf(current_phone.carrier, sizeof(current_phone.carrier), "%s", update->data.cellular.carrier);
        if (update->data.cellular.signal_strength)
        {
            current_phone.has_signal = update->data.cellular.signal_strength_count > 0;
            if (current_phone.has_signal)
                current_phone.signal = update->data.cellular.signal_strength[0];
        }
        if (update->data.cellular.has_airplane_mode)
            current_phone.airplane = update->data.cellular.airplane_mode;
        break;
    case RTCP_PHONE_STATUS_CALL:
        if (update->data.call.has_status)
        {
            current_phone.has_call = true;
            current_phone.call = update->data.call.status;
        }
        break;
    }
    pthread_mutex_unlock(&metadata_lock);
}

void demo_route_update(const rtcp_route_details_t *update, void *context)
{
    (void)context;
    pthread_mutex_lock(&metadata_lock);
    if (update->invalidated)
    {
        current_route = (demo_route_t){ 0 };
        memset(&guidance, 0, sizeof(guidance));
    }
    else
    {
        const rtcp_route_guidance_t *route = &update->guidance;
        copy_field(guidance.remaining, sizeof(guidance.remaining), route->distance_remaining);
        if (update->maneuver_indices)
        {
            guidance.count = update->maneuver_index_count < 3 ? update->maneuver_index_count : 3;
            memcpy(guidance.order, update->maneuver_indices, guidance.count * sizeof(uint16_t));
        }
        if (update->has_lane_index)
        {
            guidance.indexed = true;
            guidance.lane_index = update->lane_index;
        }
        if (update->has_lanes_shown)
        {
            guidance.hidden = !update->lanes_shown;
            if (guidance.hidden)
                guidance.lanes[0] = 0;
        }
        if (route->road)
            snprintf(current_route.road, sizeof(current_route.road), "%s", route->road);
        if (route->destination)
            snprintf(current_route.destination, sizeof(current_route.destination), "%s", route->destination);
        if (route->distance_to_maneuver)
            snprintf(current_route.distance, sizeof(current_route.distance), "%s", route->distance_to_maneuver);
    }
    pthread_mutex_unlock(&metadata_lock);
}

void demo_phone_snapshot(carplay_phone_track_t *track, demo_phone_status_t *phone, demo_route_t *route)
{
    pthread_mutex_lock(&metadata_lock);
    *track = current_track;
    *phone = current_phone;
    *route = current_route;
    pthread_mutex_unlock(&metadata_lock);
}
