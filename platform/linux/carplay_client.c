#define _GNU_SOURCE
#define CARPLAY_WIRE_ONLY
#include "service_ipc.h"

#include <errno.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

struct cp_client
{
    int control, video;
    char directory[sizeof(((struct sockaddr_un *)0)->sun_path)];
    uint32_t capabilities;
    bool watching, owner, configured, awaiting_idr;
    uint64_t diagnostic_at, details_deadline;
    cp_state state;
    uint8_t header[DEMO_VIDEO_HEADER];
    cp_video_header packet;
    uint8_t *payload;
    size_t received, capacity;
};

void cp_client_reset_video(cp_client *client)
{
    if (!client)
        return;
    if (client->video >= 0)
        close(client->video);
    client->video = -1;
    client->received = client->packet.size = 0;
    client->configured = false;
    client->awaiting_idr = true;
}

static int disconnect_client(cp_client *client, int result)
{
    cp_client_reset_video(client);
    if (client->owner && result < 0)
        fprintf(stderr, "carplay: HMI control disconnect rc=%d details_pending=%u\n", result, client->details_deadline != 0);
    if (client->control >= 0)
        close(client->control);
    client->details_deadline = 0;
    client->control = -1;
    client->owner = false;
    return result;
}

void cp_client_close(cp_client *client)
{
    if (client)
    {
        disconnect_client(client, CP_OK);
        free(client->payload);
        free(client);
    }
}

static int receive(cp_client *client, char *reply, int timeout_ms)
{
    struct pollfd descriptor = { .fd = client->control, .events = POLLIN };
    int ready = poll(&descriptor, 1, timeout_ms);
    if (!ready)
        return 0;
    if (ready < 0)
        return disconnect_client(client, CP_EIO);
    ssize_t size = recv(client->control, reply, DEMO_CONTROL_MAX, MSG_TRUNC);
    if (size <= 0 || size >= DEMO_CONTROL_MAX || memchr(reply, '\0', (size_t)size))
        return disconnect_client(client, CP_EIO);
    reply[size] = '\0';
    return 1;
}

/* A synchronous UI command may overtake an outstanding metadata refresh.
 * Consume its reply first so a DETAILS packet can never become a command ACK. */
static int finish_details(cp_client *client, char *reply, int timeout_ms)
{
    int result = receive(client, reply, timeout_ms);
    if (result)
        client->details_deadline = 0;
    else if (timeout_ms || demo_video_now_ms() >= client->details_deadline)
        return disconnect_client(client, CP_ETIMEDOUT);
    return result;
}

static int exchange(cp_client *client, const char *request, char *reply)
{
    if (!client)
        return CP_EINVAL;
    if (client->watching)
        return CP_ESTATE;
    if (client->details_deadline)
    {
        int pending = finish_details(client, reply, 250);
        if (pending < 0)
            return pending;
    }
    size_t size = strlen(request);
    if (client->control < 0 || send(client->control, request, size, MSG_NOSIGNAL) != (ssize_t)size)
        return disconnect_client(client, CP_EIO);
    int result = receive(client, reply, 250);
    if (!result)
        return disconnect_client(client, CP_ETIMEDOUT);
    return result == 1 ? CP_OK : result;
}

static int command(cp_client *client, const char *request)
{
    char reply[DEMO_CONTROL_MAX];
    int result = exchange(client, request, reply);
    if (result != CP_OK)
        return result;
    if (!strcmp(reply, "OK 0"))
        return CP_OK;
    if (!strncmp(reply, "ERR -", 5) && reply[5] >= '1' && reply[5] <= '7' && !reply[6])
        return '0' - reply[5];
    return disconnect_client(client, CP_EIO);
}

cp_client *cp_client_open(const char *directory)
{
    if (!directory)
        directory = CP_STATE_DIRECTORY;
    cp_client *client = calloc(1, sizeof(*client));
    if (!client)
        return NULL;
    client->video = -1;
    client->control = demo_socket_connect(directory, DEMO_CONTROL_SOCKET, SOCK_SEQPACKET);
    if (client->control < 0)
    {
        free(client);
        return NULL;
    }
    strcpy(client->directory, directory);
    char reply[DEMO_CONTROL_MAX];
    uint64_t mask;
    int result = exchange(client, "VERSION", reply);
    if (result == CP_OK && !strcmp(reply, DEMO_VERSION_REPLY))
    {
        result = exchange(client, "CAPS", reply);
        if (result == CP_OK && !strncmp(reply, DEMO_CAPS_PREFIX, sizeof(DEMO_CAPS_PREFIX) - 1) &&
            demo_parse_number(reply + sizeof(DEMO_CAPS_PREFIX) - 1, &mask) && mask <= UINT32_MAX)
        {
            client->capabilities = (uint32_t)mask;
            return client;
        }
    }
    cp_client_close(client);
    errno = result == CP_ETIMEDOUT ? ETIMEDOUT : result == CP_OK ? EPROTONOSUPPORT
                                                                 : EIO;
    return NULL;
}

uint32_t cp_client_capabilities(const cp_client *client)
{
    return client ? client->capabilities : 0;
}

static void apply_state(cp_client *client, const cp_state *state)
{
    if (client->state.session != state->session || client->state.stream != state->stream || !(state->flags & CP_VIDEO))
        cp_client_reset_video(client);
    client->state = *state;
}

static int snapshot(cp_client *client, cp_state *state, char *reply)
{
    if (!demo_status_decode(reply, state))
        return disconnect_client(client, CP_EIO);
    apply_state(client, state);
    return CP_OK;
}

int cp_client_status(cp_client *client, cp_state *state)
{
    if (!state)
        return CP_EINVAL;
    char reply[DEMO_CONTROL_MAX];
    int result = exchange(client, "STATUS", reply);
    return result == CP_OK ? snapshot(client, state, reply) : result;
}

int cp_client_watch(cp_client *client)
{
    if (!client || client->owner)
        return client ? CP_ESTATE : CP_EINVAL;
    int result = command(client, "WATCH");
    if (result == CP_OK)
        client->watching = true;
    return result;
}

int cp_client_next(cp_client *client, cp_state *state, int timeout_ms)
{
    if (!client || !state || timeout_ms < -1)
        return CP_EINVAL;
    if (!client->watching || client->control < 0)
        return CP_ESTATE;
    char reply[DEMO_CONTROL_MAX];
    int result = receive(client, reply, timeout_ms);
    if (result != 1)
        return result;
    return snapshot(client, state, reply) == CP_OK ? 1 : CP_EIO;
}

int cp_client_follow(cp_client *client, cp_client *observer, cp_state *state)
{
    if (!client || !observer || !state || strcmp(client->directory, observer->directory))
        return CP_EINVAL;
    if (!client->owner)
        return CP_ESTATE;
    int result = cp_client_next(observer, state, 0);
    if (result == 1)
        apply_state(client, state);
    return result;
}

void cp_client_wait(cp_client *client, cp_client *observer, int timeout_ms)
{
    struct pollfd fds[] = {
        { .fd = client ? client->video : -1, .events = POLLIN },
        { .fd = observer ? observer->control : -1, .events = POLLIN },
        { .fd = client && client->details_deadline ? client->control : -1, .events = POLLIN },
    };
    poll(fds, 3, timeout_ms);
}

int cp_client_claim(cp_client *client, bool claim)
{
    int result = command(client, claim ? "UI 1" : "UI 0");
    if (result == CP_OK)
    {
        client->owner = claim;
        if (!claim)
        {
            cp_client_reset_video(client);
            client->state = (cp_state){ 0 };
        }
    }
    return result;
}

int cp_client_send(cp_client *client, const cp_request *request)
{
    if (!client || !request)
        return CP_EINVAL;
    if (!client->owner)
        return CP_ESTATE;
    static const struct
    {
        const char *verb;
        unsigned count;
    } commands[] = {
        [CP_DISPLAY] = { "DISPLAY", 4 },
        [CP_PROJECTION] = { "PROJECTION", 1 },
        [CP_APPEARANCE] = { "APPEARANCE", 3 },
        [CP_TOUCH] = { "TOUCH", 6 },
        [CP_RELEASE] = { "RELEASE", 0 },
        [CP_KEYFRAME] = { "KEYFRAME", 0 },
        [CP_PAIR] = { "PAIR", 0 },
        [CP_CONFIRM] = { "CONFIRM", 1 },
        [CP_VOLUME] = { "VOLUME", 1 },
        [CP_KEY] = { "KEY", 1 },
        [CP_MUTE] = { "MUTE", 1 },
    };
    cp_command code = request->command;
    if (code < CP_DISPLAY || code > CP_KEY)
        return CP_EINVAL;
    char message[160];
    int used = snprintf(message, sizeof(message), "%s", commands[code].verb);
    if ((code >= CP_PROJECTION && code <= CP_KEYFRAME) || code == CP_KEY)
    {
        if (request->session != client->state.session || request->stream != client->state.stream)
            return CP_ESTATE;
        used += snprintf(message + used, sizeof(message) - used, " %" PRIu64 " %" PRIu32, request->session, request->stream);
    }
    if (code == CP_CONFIRM)
    {
        if (!request->pairing || request->pairing != client->state.pairing)
            return CP_ESTATE;
        used += snprintf(message + used, sizeof(message) - used, " %" PRIu64, request->pairing);
    }
    for (unsigned index = 0; index < commands[code].count; ++index)
        used += snprintf(message + used, sizeof(message) - used, " %" PRIu32, request->args[index]);
    return command(client, message);
}

static int parse_details(char *reply, cp_details *details)
{
    cp_details value = { 0 };
    int end = 0;
    if (sscanf(reply, "DETAILS 1 %" SCNu64 " %" SCNd64 " %d %u %u %u %u %u %u %u %u %u %u %u %u %u %u %d %d %d %d%n",
               &value.session, &value.utc, &value.offset_minutes, &value.has_zone, &value.has_playing,
               &value.has_duration, &value.has_elapsed, &value.duration_ms, &value.elapsed_ms, &value.artwork_revision,
               &value.mode, &value.speed, &value.advertised, &value.requested, &value.motion, &value.sent, &value.failed,
               &value.latitude, &value.longitude, &value.end_latitude, &value.end_longitude, &end) != 21 ||
        reply[end] != '\n')
        return CP_EIO;
    char *cursor = reply + end + 1;
    char *fields[] = { value.album, value.remaining, value.maneuvers[0], value.maneuvers[1], value.maneuvers[2], value.lanes };
    const size_t limits[] = { sizeof(value.album), sizeof(value.remaining), sizeof(value.maneuvers[0]),
                              sizeof(value.maneuvers[1]), sizeof(value.maneuvers[2]), sizeof(value.lanes) };
    for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i)
    {
        char *line = strsep(&cursor, "\n");
        if (!line || strlen(line) >= limits[i])
            return CP_EIO;
        strcpy(fields[i], line);
    }
    *details = value;
    return CP_OK;
}

int cp_client_details(cp_client *client, cp_details *details)
{
    if (!client || !details || !client->owner)
        return CP_ESTATE;
    if (!(client->capabilities & CP_CAP_DETAILS))
        return CP_ENOTSUP;
    char reply[DEMO_CONTROL_MAX];
    int result = exchange(client, "DETAILS", reply);
    if (result != CP_OK)
        return result;
    return parse_details(reply, details);
}

int cp_client_poll_details(cp_client *client, cp_details *details)
{
    if (!client || !details || !client->owner)
        return CP_ESTATE;
    if (!(client->capabilities & CP_CAP_DETAILS))
        return CP_ENOTSUP;
    if (!client->details_deadline)
    {
        if (send(client->control, "DETAILS", 7, MSG_NOSIGNAL) != 7)
            return disconnect_client(client, CP_EIO);
        client->details_deadline = demo_video_now_ms() + 3000;
    }
    char reply[DEMO_CONTROL_MAX];
    int result = finish_details(client, reply, 0);
    if (result != 1)
        return result;
    return parse_details(reply, details) == CP_OK ? 1 : CP_EIO;
}

int cp_client_simulate(cp_client *client, const cp_details *details)
{
    if (!client || !client->owner || !details)
        return CP_ESTATE;
    if (!(client->capabilities & CP_CAP_SIMULATION))
        return CP_ENOTSUP;
    char request[128];
    snprintf(request, sizeof(request), "SIMULATE %u %lld %lld %lld %lld %u", details->mode,
             details->latitude + 90000000LL, details->longitude + 180000000LL,
             details->end_latitude + 90000000LL, details->end_longitude + 180000000LL, details->speed);
    return command(client, request);
}

int cp_client_cover(cp_client *client, uint32_t revision, uint8_t data[CP_COVER_MAX])
{
    if (!client || !client->owner || client->watching || !revision || !data)
        return CP_ESTATE;
    /* The launcher can retry cover reads after applying pending metadata. */
    if (client->details_deadline)
        return CP_ENOENT;
    char request[32];
    int size = snprintf(request, sizeof(request), "COVER %" PRIu32, revision);
    if (send(client->control, request, size, MSG_NOSIGNAL) != size)
        return disconnect_client(client, CP_EIO);
    struct pollfd descriptor = { .fd = client->control, .events = POLLIN };
    int ready = poll(&descriptor, 1, 250);
    if (ready <= 0)
        return disconnect_client(client, ready ? CP_EIO : CP_ETIMEDOUT);
    ssize_t length = recv(client->control, data, CP_COVER_MAX, MSG_TRUNC);
    if (length <= 0 || length > CP_COVER_MAX)
        return disconnect_client(client, CP_EIO);
    return length == 6 && !memcmp(data, "ERR -6", 6) ? CP_ENOENT : (int)length;
}

int cp_client_pairings(cp_client *client, bool refresh, char rows[CP_PAIRINGS_SIZE])
{
    if (!client || !client->owner || !rows)
        return CP_ESTATE;
    rows[0] = 0;
    if (!(client->capabilities & CP_CAP_PAIRINGS))
        return CP_ENOTSUP;
    char reply[DEMO_CONTROL_MAX];
    int result = exchange(client, refresh ? "PAIRINGS" : "PAIRINGS?", reply);
    if (result != CP_OK)
        return result;
    if (!strcmp(reply, "BUSY"))
        return 1;
    if (strncmp(reply, "LIST ", 5) && strncmp(reply, "MORE ", 5))
        return CP_EIO;
    _Static_assert(CP_PAIRINGS_SIZE >= DEMO_CONTROL_MAX, "pairing snapshot capacity");
    strcpy(rows, reply + 5);
    return reply[0] == 'M' ? CP_ENOMEM : CP_OK;
}

int cp_client_forget(cp_client *client, uint64_t token)
{
    if (!client || !client->owner || !(client->capabilities & CP_CAP_PAIRINGS))
        return CP_ESTATE;
    char message[32];
    snprintf(message, sizeof(message), "FORGET %" PRIu64, token);
    return command(client, message);
}

static int video_error(cp_client *client, int result, const char *reason)
{
    demo_video_diagnostic(&client->diagnostic_at, "client", reason, client->state.session, client->state.stream);
    cp_client_reset_video(client);
    return result;
}

int cp_client_video(cp_client *client, cp_video_header *header, const uint8_t **payload)
{
    if (!client || !header || !payload)
        return CP_EINVAL;
    if (!client->owner || !(client->state.flags & CP_VIDEO))
        return CP_ESTATE;
    if (client->video < 0)
    {
        client->video = demo_socket_connect(client->directory, DEMO_VIDEO_SOCKET, SOCK_STREAM);
        if (client->video < 0)
            return video_error(client, CP_EIO, "connect");
    }
    for (;;)
    {
        bool reading_header = !client->packet.size;
        size_t expected = reading_header ? sizeof(client->header) : client->packet.size;
        uint8_t *destination = reading_header ? client->header : client->payload;
        ssize_t amount = recv(client->video, destination + client->received, expected - client->received, 0);
        if (amount < 0 && (errno == EAGAIN || errno == EINTR))
            return 0;
        if (amount <= 0)
            return video_error(client, CP_EIO, amount ? "receive" : "eof");
        client->received += (size_t)amount;
        if (client->received < expected)
            continue;
        client->received = 0;
        if (!reading_header)
            break;
        if (!demo_video_decode_header(client->header, &client->packet))
            return video_error(client, CP_EIO, "invalid-header");
        if (client->packet.session != client->state.session || client->packet.stream != client->state.stream)
            return video_error(client, CP_ESTATE, "stale-generation");
        if (client->packet.size > client->capacity)
        {
            uint8_t *data = realloc(client->payload, client->packet.size);
            if (!data)
                return video_error(client, CP_ENOMEM, "allocation");
            client->payload = data;
            client->capacity = client->packet.size;
        }
    }
    if (client->packet.configuration)
    {
        client->configured = true;
        client->awaiting_idr = true;
    }
    else
    {
        if (!client->configured || (client->awaiting_idr && !demo_video_contains_idr(client->payload, client->packet.size)))
        {
            demo_video_diagnostic(&client->diagnostic_at, "client", client->configured ? "waiting-idr" : "waiting-config",
                                  client->state.session, client->state.stream);
            client->packet.size = 0;
            return 0;
        }
        client->awaiting_idr = false;
    }
    *header = client->packet;
    *payload = client->payload;
    client->packet.size = 0;
    return 1;
}
