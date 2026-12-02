#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "bg_msgs.h"

#define NS_PER_MS UINT64_C(1000000)
#define LIMIT_NS (100 * NS_PER_MS)

typedef struct {
    uint64_t time_ns;
    unsigned beam_on;
} event_t;

enum row_result { ROW_END, ROW_OK, ROW_INVALID };

static bool read_number(const char **cursor, uint64_t *number)
{
    if (**cursor < '0' || **cursor > '9')
        return false;
    char *end;
    errno = 0;
    uintmax_t value = strtoumax(*cursor, &end, 10);
    if (errno == ERANGE || value > UINT64_MAX)
        return false;
    *cursor = end;
    *number = (uint64_t)value;
    return true;
}

static enum row_result read_event(FILE *file, bool journal, const event_t *previous,
                                  event_t *event)
{
    char line[96];
    if (!fgets(line, sizeof(line), file))
        return ferror(file) ? ROW_INVALID : ROW_END;

    const char *cursor = line;
    uint64_t time_ns, on, reason;
    if (!read_number(&cursor, &time_ns) || *cursor++ != ',' ||
        !read_number(&cursor, &on) || on > 1)
        return ROW_INVALID;
    if (journal && (*cursor++ != ',' || !read_number(&cursor, &reason) ||
                    reason > BG_HOLD_OPERATOR))
        return ROW_INVALID;
    if (*cursor == '\r')
        ++cursor;
    if (strcmp(cursor, "\n") != 0 || on == previous->beam_on ||
        time_ns < previous->time_ns)
        return ROW_INVALID;

    *event = (event_t){time_ns, (unsigned)on};
    return ROW_OK;
}

static void print_ms(FILE *out, uint64_t magnitude_ns)
{
    fprintf(out, "%" PRIu64 ".%06" PRIu64, magnitude_ns / NS_PER_MS,
            magnitude_ns % NS_PER_MS);
}

static bool report(FILE *expected, FILE *journal, FILE *out)
{
    fputs("<!doctype html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">\n"
          "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
          "<title>Controller timing test</title>\n"
          "<style>body{font:1rem system-ui;margin:1rem;color:#172b39;background:#fff}"
          "table{border-collapse:collapse}th,td{text-align:left;padding:.4rem .8rem;"
          "border-bottom:1px solid #c3cdd4}td:nth-child(2){font-variant-numeric:tabular-nums}"
          "</style></head><body><main>\n"
          "<h1>Controller timing test</h1>\n"
          "<p>100 ms reference. Each transition passes when its absolute error is at most 100 ms.</p>\n"
          "<p>Error is the journal time minus the expected time. A negative value means early.</p>\n"
          "<table><thead><tr><th scope=\"col\">Transition</th><th scope=\"col\">Error (ms)</th>"
          "<th scope=\"col\">Result</th></tr></thead><tbody>\n", out);

    event_t last_expected = {0}, last_actual = {0};
    uint64_t largest = 0;
    size_t count = 0;
    for (;;) {
        event_t scheduled, actual;
        enum row_result expected_row = read_event(expected, false, &last_expected, &scheduled);
        enum row_result journal_row = read_event(journal, true, &last_actual, &actual);
        if (expected_row == ROW_END && journal_row == ROW_END)
            break;
        if (expected_row != ROW_OK || journal_row != ROW_OK ||
            scheduled.beam_on != actual.beam_on) {
            fprintf(stderr, "Invalid or unmatched transition at row %zu\n", count + 1);
            return false;
        }

        bool early = actual.time_ns < scheduled.time_ns;
        uint64_t error = early ? scheduled.time_ns - actual.time_ns
                               : actual.time_ns - scheduled.time_ns;
        if (error > largest)
            largest = error;
        fprintf(out, "<tr><td>Beam %s</td><td>", actual.beam_on ? "on" : "off");
        if (error)
            fputc(early ? '-' : '+', out);
        print_ms(out, error);
        fprintf(out, "</td><td>%s</td></tr>\n", error <= LIMIT_NS ? "Pass" : "Fail");
        last_expected = scheduled;
        last_actual = actual;
        ++count;
    }
    if (!count || last_expected.beam_on) {
        fputs("Expected transitions must include a complete beam cycle\n", stderr);
        return false;
    }
    fprintf(out, "</tbody></table>\n<p>Transitions checked: %zu</p>\n"
                 "<p><strong>Overall: %s</strong></p>\n<p>Largest absolute error: ",
            count, largest <= LIMIT_NS ? "Pass" : "Fail");
    print_ms(out, largest);
    fputs(" ms</p>\n</main></body></html>\n", out);
    return true;
}

static int write_report(FILE *expected, FILE *journal, const char *path)
{
    char *temporary = malloc(strlen(path) + sizeof(".XXXXXX"));
    if (!temporary) {
        perror("Allocate report path");
        return EXIT_FAILURE;
    }
    sprintf(temporary, "%s.XXXXXX", path);
    int fd = mkstemp(temporary);
    if (fd == -1) {
        perror("Create report");
        free(temporary);
        return EXIT_FAILURE;
    }

    bool complete = false;
    FILE *out = fdopen(fd, "w");
    if (out) {
        complete = report(expected, journal, out);
        if (ferror(out)) {
            fputs("Could not write report\n", stderr);
            complete = false;
        }
        if (fclose(out) == EOF) {
            perror("Close report");
            complete = false;
        }
    } else {
        perror("Open report stream");
        close(fd);
    }
    if (complete && rename(temporary, path) == -1) {
        perror("Save report");
        complete = false;
    }
    if (!complete)
        unlink(temporary);
    free(temporary);
    return complete ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "Usage: %s expected.csv journal.csv report.html\n", argv[0]);
        return EXIT_FAILURE;
    }
    FILE *expected = fopen(argv[1], "r");
    if (!expected) {
        perror("Open expected transitions");
        return EXIT_FAILURE;
    }
    FILE *journal = fopen(argv[2], "r");
    if (!journal) {
        perror("Open controller journal");
        fclose(expected);
        return EXIT_FAILURE;
    }
    int status = write_report(expected, journal, argv[3]);
    fclose(journal);
    fclose(expected);
    return status;
}
