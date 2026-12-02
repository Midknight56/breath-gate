#include "bg_msgs.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <time.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: tracker-in value_mm\n");
        return 2;
    }
    char *end;
    errno = 0;
    double value = strtod(argv[1], &end);
    if (errno || end == argv[1] || *end || !isfinite(value)) {
        fprintf(stderr, "Expected a finite position in millimetres\n");
        return 2;
    }

    int connection = name_open(BG_GATE_NAME, 0);
    if (connection == -1) {
        perror("open gate");
        return 1;
    }
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("sample clock");
        name_close(connection);
        return 1;
    }
    bg_sample_t sample = {
        .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0},
        .sequence = 1, .quality = BG_QUALITY_GOOD, .value_mm = value,
        .capture_ns = (uint64_t)now.tv_sec * 1000000000u + now.tv_nsec
    };
    int result = MsgSend(connection, &sample, sizeof(sample), NULL, 0);
    if (result == -1)
        perror("send sample");
    name_close(connection);
    return result == -1;
}
