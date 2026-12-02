#include "bg_msgs.h"

#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[1], "--as-reader") == 0) {
        const unsigned reader_id = 65534;
        if (setgroups(0, NULL) == 0 && setgid(reader_id) == 0 &&
            setuid(reader_id) == 0 && geteuid() == reader_id)
            execv(argv[2], argv + 2);
        perror("launch as console reader");
        return 1;
    }
    if (argc != 2 && argc != 3)
        return 1;
    unsigned count = (unsigned)strtoul(argv[1], NULL, 10);
    int curve = argc == 3 && strcmp(argv[2], "--curve") == 0;
    int connection = name_open(BG_GATE_NAME, 0);
    if (connection == -1) {
        perror("open controller");
        return 1;
    }

    const struct timespec step = {.tv_nsec = 20000000};
    for (unsigned index = 1; index <= count; ++index) {
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
            return 1;
        double fraction = (double)index / count;
        double value = 0;
        if (curve) {
            if (fraction <= 0.2)
                value = -4.25 - 10 * fraction;
            else if (fraction <= 0.8)
                value = -6.25 + 20 * (fraction - 0.2);
            else
                value = 5.75 - 7.5 * (fraction - 0.8);
        }
        bg_sample_t sample = {
            .header = { BG_MSG_SAMPLE, BG_WIRE_VERSION, 0 },
            .sequence = index,
            .quality = BG_QUALITY_GOOD,
            .capture_ns = (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec,
            .value_mm = value
        };
        if (MsgSend(connection, &sample, sizeof(sample), NULL, 0) == -1) {
            perror("send test sample");
            return 1;
        }
        nanosleep(&step, NULL);
    }
    return name_close(connection) == -1;
}
