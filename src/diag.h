/*
 * diag.h — diagnostics (error reporting) shared by every compiler phase.
 *
 * Every error has the form   file:line:col: error[PHASE]: message
 * (LANGUAGE_SPEC.md §10). Before writing an error to stderr, stdout is
 * flushed, so program output and errors appear in the order they happened.
 */
#ifndef TRQ_DIAG_H
#define TRQ_DIAG_H

/* trqc exit codes (LANGUAGE_SPEC.md §10). */
enum {
    EXIT_OK = 0,
    EXIT_COMPILE_ERROR = 1,
    EXIT_USAGE_ERROR = 2,
    EXIT_RUNTIME_ERROR = 3
};

typedef enum {
    PHASE_LEX, /* lexical analysis */
    PHASE_SYN, /* syntax analysis */
    PHASE_SEM, /* semantic analysis */
    PHASE_RUN  /* the VM, at run time */
} DiagPhase;

/* After this many errors a phase should stop (protects against floods,
 * e.g. a binary file that is all illegal characters). */
#define DIAG_MAX_ERRORS 100

void diag_set_file(const char *file_name);
void diag_error(DiagPhase phase, int line, int column, const char *format, ...);
int diag_error_count(void);
int diag_limit_reached(void);

#endif
