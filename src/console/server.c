#include "bg_msgs.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
#include <netinet/in.h>
#include <pwd.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static const char writer_account[] = "qnxuser";

enum { JOURNAL_BYTES = 8192, TRACE_ROWS = 96 };

typedef struct {
    uint64_t time_ns;
    unsigned on;
    unsigned reason;
} transition_t;

/* Return the observed denial code, or zero if the console cannot safely serve. */
static int beam_write_denial(void)
{
    const struct passwd *writer = getpwnam(writer_account);
    if (!writer || geteuid() == 0 || geteuid() == writer->pw_uid) {
        fputs("Console needs a separate unprivileged account\n", stderr);
        return 0;
    }
    int device = open(BG_BEAM_PATH, O_WRONLY | O_CLOEXEC);
    if (device >= 0) {
        close(device);
        fputs("Console account has beam write access\n", stderr);
        return 0;
    }
    int error = errno;
    if (error != EACCES && error != EPERM) {
        perror("Check beam write access");
        return 0;
    }
    return error;
}

static bool read_state(bg_state_t *state)
{
    const uint64_t timeout = 250000000;
    const bg_header_t request = {BG_MSG_STATE, BG_WIRE_VERSION, 0};
    int channel = name_open(BG_GATE_NAME, 0);
    if (channel == -1)
        return false;
    bool read = TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                             NULL, &timeout, NULL) != -1 &&
                MsgSend(channel, &request, sizeof(request), state, sizeof(*state)) == 0;
    name_close(channel);
    return read && state->header.type == BG_MSG_STATE &&
           state->header.version == BG_WIRE_VERSION && state->header.reserved == 0 &&
           state->mode <= BG_MODE_PHASE && state->beam_on <= 1 &&
           isfinite(state->low_mm) && isfinite(state->high_mm) &&
           isfinite(state->last_sample_mm);
}

static int recent_transitions(const char *path, transition_t rows[TRACE_ROWS])
{
    FILE *journal = fopen(path, "r");
    if (!journal)
        return -1;
    int count = -1;
    long end;
    if (fseek(journal, 0, SEEK_END) == 0 && (end = ftell(journal)) >= 0 &&
        fseek(journal, end > JOURNAL_BYTES ? end - JOURNAL_BYTES : 0, SEEK_SET) == 0) {
        char line[128];
        count = 0;
        if (end > JOURNAL_BYTES)
            fgets(line, sizeof(line), journal);
        while (fgets(line, sizeof(line), journal)) {
            transition_t row;
            int parsed = 0;
            if (sscanf(line, "%" SCNu64 ",%u,%u%n",
                       &row.time_ns, &row.on, &row.reason, &parsed) == 3 &&
                line[parsed] == '\n' && row.on <= 1 && row.reason <= BG_HOLD_OPERATOR)
                rows[count++ % TRACE_ROWS] = row;
        }
        if (ferror(journal))
            count = -1;
    }
    fclose(journal);
    return count;
}

static void headers(FILE *reply, const char *status, const char *type)
{
    fprintf(reply, "HTTP/1.1 %s\r\nContent-Type: %s\r\n"
            "Connection: close\r\nCache-Control: no-store\r\n"
            "X-Content-Type-Options: nosniff\r\n"
            "Content-Security-Policy: default-src 'self'; object-src 'none'; "
            "base-uri 'none'; form-action 'none'; style-src 'self' 'unsafe-inline'\r\n"
            "\r\n", status, type);
}

static void state_reply(FILE *reply, const char *journal)
{
    bg_state_t state = {0};
    const bool live = read_state(&state);
    struct timespec now = {0};
    clock_gettime(CLOCK_MONOTONIC, &now);
    const uint64_t observed_ns = (uint64_t)now.tv_sec * UINT64_C(1000000000) + now.tv_nsec;
    transition_t rows[TRACE_ROWS];
    const int count = recent_transitions(journal, rows);
    headers(reply, "200 OK", "application/json");
    fputs("{\"state\":", reply);
    if (live) {
        const bg_counters_t *c = &state.counters;
        fprintf(reply,
                "{\"mode\":%u,\"lowMm\":%.17g,\"highMm\":%.17g,"
                "\"phaseFromPpm\":%u,\"phaseToPpm\":%u,"
                "\"beamOn\":%s,\"holdReason\":%u,\"dutyPpm\":%u,"
                "\"samples\":\"%" PRIu64 "\",\"accepted\":\"%" PRIu64 "\","
                "\"held\":\"%" PRIu64 "\",\"stale\":\"%" PRIu64 "\","
                "\"lastSampleMm\":%.17g,\"lastCaptureNs\":\"%" PRIu64 "\","
                "\"observedNs\":\"%" PRIu64 "\"}",
                state.mode, state.low_mm, state.high_mm,
                state.phase_start_ppm, state.phase_end_ppm,
                state.beam_on ? "true" : "false", state.hold_reason, state.duty_ppm,
                c->samples, c->accepted, c->held, c->stale,
                state.last_sample_mm, state.last_capture_ns, observed_ns);
    } else {
        fputs("null", reply);
    }
    fputs(",\"journal\":", reply);
    if (count < 0) {
        fputs("null", reply);
    } else {
        fputc('[', reply);
        int first = count > TRACE_ROWS ? count - TRACE_ROWS : 0;
        for (int index = first; index < count; ++index) {
            const transition_t *row = &rows[index % TRACE_ROWS];
            fprintf(reply, "%s{\"timeNs\":\"%" PRIu64 "\",\"on\":%s,\"reason\":%u}",
                    index > first ? "," : "", row->time_ns,
                    row->on ? "true" : "false", row->reason);
        }
        fputc(']', reply);
    }
    fputs("}\n", reply);
}

static void send_file(FILE *reply, const char *path, const char *type)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        headers(reply, "404 Not Found", "text/plain; charset=utf-8");
        fputs("File unavailable\n", reply);
        return;
    }
    headers(reply, "200 OK", type);
    char chunk[4096];
    size_t length;
    while ((length = fread(chunk, 1, sizeof(chunk), file)) != 0 &&
           fwrite(chunk, 1, length, reply) == length) {}
    fclose(file);
}

static void respond(FILE *reply, const char *path, const char *assets,
                    const char *journal, const char *report)
{
    if (strcmp(path, "/state") == 0) {
        state_reply(reply, journal);
        return;
    }
    if (strcmp(path, "/report") == 0) {
        send_file(reply, report, "text/html; charset=utf-8");
        return;
    }
    static const struct { const char *route, *file, *type; } pages[] = {
        {"/", "therapist.html", "text/html"},
        {"/physicist", "physicist.html", "text/html"},
        {"/timing", "report.html", "text/html"},
        {"/ui.css", "ui.css", "text/css"},
        {"/ui.js", "ui.js", "text/javascript"}
    };
    for (size_t index = 0; index < sizeof(pages) / sizeof(pages[0]); ++index) {
        if (strcmp(path, pages[index].route) == 0) {
            char disk_path[1024], type[64];
            int size = snprintf(disk_path, sizeof(disk_path), "%s/%s", assets, pages[index].file);
            snprintf(type, sizeof(type), "%s; charset=utf-8", pages[index].type);
            if (size > 0 && (size_t)size < sizeof(disk_path)) {
                send_file(reply, disk_path, type);
                return;
            }
            break;
        }
    }
    headers(reply, "404 Not Found", "text/plain; charset=utf-8");
    fputs("Page unavailable\n", reply);
}

static void handle(int client, const char *assets, const char *journal, const char *report)
{
    const struct timeval deadline = {.tv_sec = 1};
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &deadline, sizeof(deadline));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &deadline, sizeof(deadline));

    char input[4096];
    size_t used = 0;
    do {
        ssize_t bytes = recv(client, input + used, sizeof(input) - 1 - used, 0);
        if (bytes <= 0) {
            close(client);
            return;
        }
        used += (size_t)bytes;
        input[used] = '\0';
    } while (used < sizeof(input) - 1 && !strstr(input, "\r\n\r\n"));

    FILE *reply = fdopen(client, "w");
    if (!reply) {
        close(client);
        return;
    }

    char method[16], path[256], version[16];
    if (!strstr(input, "\r\n\r\n") ||
        sscanf(input, "%15s %255s %15s", method, path, version) != 3 ||
        (strcmp(version, "HTTP/1.1") != 0 && strcmp(version, "HTTP/1.0") != 0)) {
        headers(reply, "400 Bad Request", "text/plain; charset=utf-8");
    } else if (strcmp(method, "GET") != 0) {
        headers(reply, "405 Method Not Allowed", "text/plain; charset=utf-8");
    } else {
        respond(reply, path, assets, journal, report);
    }
    fclose(reply);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--check-access") == 0) {
        if (!beam_write_denial())
            return 1;
        puts("PASS console account denied beam write access");
        return 0;
    }
    if (argc != 6) {
        fputs("Usage: bg-console ADDRESS PORT ASSETS JOURNAL REPORT\n", stderr);
        return 2;
    }
    struct sockaddr_in address = {.sin_family = AF_INET};
    char *end;
    long port = strtol(argv[2], &end, 10);
    if (*end || port < 1024 || port > 65535 ||
        inet_pton(AF_INET, argv[1], &address.sin_addr) != 1)
        return 2;
    address.sin_port = htons((uint16_t)port);
    int denial = beam_write_denial();
    if (!denial)
        return 1;

    signal(SIGPIPE, SIG_IGN);
    int server = socket(AF_INET, SOCK_STREAM, 0);
    if (server == -1 || bind(server, (struct sockaddr *)&address, sizeof(address)) == -1 ||
        listen(server, 8) == -1) {
        perror("Start console");
        return 1;
    }
    fprintf(stderr, "console: beam write open refused with %s\n", denial == EACCES ? "EACCES" : "EPERM");
    for (;;) {
        int client = accept(server, NULL, NULL);
        if (client >= 0) {
            handle(client, argv[3], argv[4], argv[5]);
        } else if (errno != EINTR) {
            perror("Accept console connection");
            break;
        }
    }
    close(server);
    return 1;
}
