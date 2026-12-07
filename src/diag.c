/*
 * diag.c — error reporting in the format file:line:col: error[PHASE]: message
 * (see diag.h). It counts errors so main.c can stop the pipeline after a
 * phase that reported any (interview F1).
 */
#include "diag.h"

#include <stdarg.h>
#include <stdio.h>

static const char *current_file = "<input>";
static int error_count = 0;
static int limit_notice_printed = 0;

static const char *const PHASE_NAMES[] = { "LEX", "SYN", "SEM", "RUN" };

void diag_set_file(const char *file_name)
{
    current_file = file_name;
}

/* Prints one error. When the DIAG_MAX_ERRORS-th error is reached, it also
 * prints a one-time note that the phase is stopping; any error reported
 * after that is ignored (neither printed nor counted), so the output never
 * contradicts the note. */
void diag_error(DiagPhase phase, int line, int column, const char *format, ...)
{
    va_list arguments;

    if (error_count >= DIAG_MAX_ERRORS) {
        return;
    }
    fflush(stdout);
    fprintf(stderr, "%s:%d:%d: error[%s]: ", current_file, line, column, PHASE_NAMES[phase]);
    va_start(arguments, format);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    error_count++;

    if (error_count >= DIAG_MAX_ERRORS && !limit_notice_printed) {
        fprintf(stderr, "trqc: too many errors (%d), stopping\n", DIAG_MAX_ERRORS);
        limit_notice_printed = 1;
    }
}

int diag_error_count(void)
{
    return error_count;
}

int diag_limit_reached(void)
{
    return error_count >= DIAG_MAX_ERRORS;
}
