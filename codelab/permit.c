#include "permit.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "renew") && strcmp(argv[1], "status"))) {
        fputs("Use permit renew or permit status.\n", stderr);
        return 1;
    }
    int writing = strcmp(argv[1], "renew") == 0;
    int fd = open(PERMIT_PATH, writing ? O_WRONLY : O_RDONLY);
    if (fd == -1) {
        perror(PERMIT_PATH);
        return 1;
    }

    int status;
    if (writing) {
        while ((status = devctl(fd, PERMIT_RENEW, NULL, 0, NULL)) == EOK)
            sleep(1);
    } else {
        int enabled;
        status = devctl(fd, PERMIT_STATUS, &enabled, sizeof(enabled), NULL);
        if (status == EOK)
            puts(enabled ? "ON" : "OFF");
    }

    close(fd);
    if (status != EOK) {
        fprintf(stderr, "Permit request: %s\n", strerror(status));
        return 1;
    }
    return 0;
}
