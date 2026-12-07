/*
 * lexer.c — Phase 2: the TORQUE scanner (LANGUAGE_SPEC.md §2).
 *
 * How it works
 *  - Input buffering: the file is read through two buffer halves, each
 *    followed by a sentinel byte. The scanner tests for the sentinel only
 *    when it reads a '\0', so it doesn't need an "end of buffer" check on
 *    every character (the two-buffer scheme of the Dragon Book, §3.2).
 *  - Recognition: every token class is recognized by a hand-coded DFA, one
 *    scan_* function per class. Each function implements the transition
 *    diagram drawn in docs/phase2_lexer.md. Matching is longest-match
 *    (maximal munch).
 *  - Keywords: the identifier DFA accepts a whole word, then the word is
 *    looked up in the reserved-word table. Keywords are never identifiers.
 *  - Errors: each lexical error is reported (error[LEX]) and the scanner
 *    resumes at the next character, so every error in the file is reported.
 */
#include "lexer.h"

#include "diag.h"
#include "util.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef LEXER_BUFFER_HALF
#define LEXER_BUFFER_HALF 4096 /* bytes in each buffer half */
#endif
#define SENTINEL '\0'
#define END_OF_INPUT (-1)
#define MAX_IDENTIFIER_LENGTH 31
#define MAX_SHOWN_LEXEME 40     /* longest lexeme quoted in an error message */

struct Lexer {
    FILE *file;
    /* Half A = buffer[0 .. HALF-1], its sentinel slot = buffer[HALF].
     * Half B = buffer[HALF+1 .. 2*HALF], its sentinel slot = buffer[2*HALF+1]. */
    unsigned char buffer[2 * (LEXER_BUFFER_HALF + 1)];
    unsigned char *forward;  /* next unread byte (the "forward" pointer) */
    unsigned char *data_end; /* where the file's data ends inside the last
                                loaded half, or NULL if that half is full */
    int line;                /* source position of *forward */
    int column;
    StrBuf lexeme;           /* characters of the token being scanned */
    int finished;            /* EOF reached (or error limit hit) */
};

/* The reserved-word table (§2.4), consulted after the identifier DFA accepts. */
static const struct {
    const char *word;
    TokenType type;
} RESERVED_WORDS[] = {
    { "rpm", TOK_KW_RPM },       { "fuel", TOK_KW_FUEL },
    { "car", TOK_KW_CAR },       { "convoy", TOK_KW_CONVOY },
    { "ignition", TOK_KW_IGNITION },     { "neutral", TOK_KW_NEUTRAL },
    { "bolted", TOK_KW_BOLTED },     { "on", TOK_KW_ON },
    { "off", TOK_KW_OFF },           { "engine", TOK_KW_ENGINE },
    { "exhaust", TOK_KW_EXHAUST },     { "ignite", TOK_KW_IGNITE },
    { "steer", TOK_KW_STEER },           { "detour", TOK_KW_DETOUR },
    { "gearbox", TOK_KW_GEARBOX }, { "gear", TOK_KW_GEAR },
    { "idle", TOK_KW_IDLE },         { "laps", TOK_KW_LAPS },
    { "cruise", TOK_KW_CRUISE },         { "rev", TOK_KW_REV },
    { "brake", TOK_KW_BRAKE },           { "bypass", TOK_KW_BYPASS },
    { "honk", TOK_KW_HONK },         { "refuel", TOK_KW_REFUEL },
    { "and", TOK_KW_AND },           { "or", TOK_KW_OR },
    { "not", TOK_KW_NOT },
};

/* ---- Input buffering (two halves + sentinels) ----------------------------- */

static unsigned char *half_a(Lexer *lexer) { return lexer->buffer; }
static unsigned char *half_b(Lexer *lexer) { return lexer->buffer + LEXER_BUFFER_HALF + 1; }

/* Fills one buffer half from the file and writes the sentinel right after
 * the bytes read. A short read means the file ends inside this half. */
static void load_half(Lexer *lexer, unsigned char *half)
{
    size_t count = fread(half, 1, LEXER_BUFFER_HALF, lexer->file);
    if (ferror(lexer->file)) {
        /* A read failure ends the input; say so instead of hiding it. */
        diag_error(PHASE_LEX, lexer->line, lexer->column, "error while reading the source file");
        clearerr(lexer->file);
    }
    half[count] = SENTINEL;
    lexer->data_end = (count < LEXER_BUFFER_HALF) ? half + count : NULL;
}

/* Returns the next input byte without consuming it, or END_OF_INPUT.
 * A '\0' is examined further: it is either the sentinel at the end of a
 * half (reload the other half and continue there), the sentinel at the end
 * of the data (end of input), or a real NUL byte in the source. */
static int peek_char(Lexer *lexer)
{
    for (;;) {
        unsigned char byte = *lexer->forward;
        if (byte != SENTINEL) {
            return byte;
        }
        if (lexer->forward == lexer->data_end) {
            return END_OF_INPUT;
        }
        if (lexer->forward == half_a(lexer) + LEXER_BUFFER_HALF) {
            load_half(lexer, half_b(lexer));
            lexer->forward = half_b(lexer);
        } else if (lexer->forward == half_b(lexer) + LEXER_BUFFER_HALF) {
            load_half(lexer, half_a(lexer));
            lexer->forward = half_a(lexer);
        } else {
            return byte; /* a NUL byte inside the source text */
        }
    }
}

/* Consumes one byte: moves forward, updates line:column, and appends the
 * byte to the current lexeme. Returns the byte, or END_OF_INPUT. */
static int advance_char(Lexer *lexer)
{
    int character = peek_char(lexer);
    if (character == END_OF_INPUT) {
        return END_OF_INPUT;
    }
    lexer->forward++;
    if (character == '\n') {
        lexer->line++;
        lexer->column = 1;
    } else {
        lexer->column++;
    }
    strbuf_push(&lexer->lexeme, (char)character);
    return character;
}

/* Consumes a byte that is not part of any token (whitespace, comments). */
static int skip_char(Lexer *lexer)
{
    int character = advance_char(lexer);
    strbuf_clear(&lexer->lexeme);
    return character;
}

/* ---- Character classes ------------------------------------------------------ */

static int is_letter(int c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
static int is_digit(int c) { return c >= '0' && c <= '9'; }
static int is_identifier_char(int c) { return is_letter(c) || is_digit(c) || c == '_'; }

/* ---- Helpers ---------------------------------------------------------------- */

/* Builds a token from the current lexeme. */
static Token make_token(Lexer *lexer, TokenType type, int line, int column)
{
    Token token;
    memset(&token, 0, sizeof token);
    token.type = type;
    token.lexeme = strbuf_copy(&lexer->lexeme);
    token.lexeme_length = lexer->lexeme.length;
    token.line = line;
    token.column = column;
    token.string_value = NULL;
    return token;
}

/* Copies the current lexeme into out, shortened with "..." if it is long,
 * so error messages stay readable. */
static void shown_lexeme(const Lexer *lexer, char out[MAX_SHOWN_LEXEME + 4])
{
    size_t length = lexer->lexeme.length;
    if (length > MAX_SHOWN_LEXEME) {
        memcpy(out, lexer->lexeme.data, MAX_SHOWN_LEXEME);
        strcpy(out + MAX_SHOWN_LEXEME, "...");
    } else {
        memcpy(out, lexer->lexeme.data, length + 1);
    }
}

/* Value of the character after a backslash, or -1 if the escape is not
 * allowed (§2.6): char literals allow \n \t \\ \' \0, strings allow \n \t \\ \". */
static int escape_value(int character, int in_string)
{
    switch (character) {
    case 'n': return '\n';
    case 't': return '\t';
    case '\\': return '\\';
    case '\'': return in_string ? -1 : '\'';
    case '0': return in_string ? -1 : '\0';
    case '"': return in_string ? '"' : -1;
    default: return -1;
    }
}

/* Reports an invalid escape such as \q at the position of the backslash. */
static void report_bad_escape(int line, int column, int character)
{
    if (character >= 32 && character < 127) {
        diag_error(PHASE_LEX, line, column, "invalid escape sequence '\\%c'", character);
    } else {
        diag_error(PHASE_LEX, line, column, "invalid escape sequence (backslash followed by byte 0x%02X)",
                   (unsigned)character);
    }
}

/* ---- Whitespace and comments -------------------------------------------------- */

/* DFA for a block comment #[ ... ]#, entered after "#[". It ends at the
 * first "]#" (comments don't nest). */
static void skip_block_comment(Lexer *lexer, int line, int column)
{
    for (;;) {
        int character = skip_char(lexer);
        if (character == END_OF_INPUT) {
            diag_error(PHASE_LEX, line, column, "unterminated block comment");
            return;
        }
        if (character == ']' && peek_char(lexer) == '#') {
            skip_char(lexer);
            return;
        }
    }
}

/* Skips whitespace, line comments "# ..." and block comments "#[ ... ]#". */
static void skip_whitespace_and_comments(Lexer *lexer)
{
    for (;;) {
        int character = peek_char(lexer);
        if (character == ' ' || character == '\t' || character == '\r' || character == '\n') {
            skip_char(lexer);
        } else if (character == '#') {
            int line = lexer->line;
            int column = lexer->column;
            skip_char(lexer);
            if (peek_char(lexer) == '[') {
                skip_char(lexer);
                skip_block_comment(lexer, line, column);
            } else {
                while ((character = peek_char(lexer)) != '\n' && character != END_OF_INPUT) {
                    skip_char(lexer);
                }
            }
        } else {
            return;
        }
    }
}

/* ---- Token DFAs ------------------------------------------------------------------- */

/* Identifier DFA [A-Za-z][A-Za-z0-9_]*, then reserved-word lookup (§2.3, §2.4). */
static Token scan_identifier(Lexer *lexer, int line, int column)
{
    TokenType type = TOK_IDENT;

    while (is_identifier_char(peek_char(lexer))) {
        advance_char(lexer);
    }
    if (lexer->lexeme.length > MAX_IDENTIFIER_LENGTH) {
        diag_error(PHASE_LEX, line, column, "identifier too long (%lu characters, maximum is %d)",
                   (unsigned long)lexer->lexeme.length, MAX_IDENTIFIER_LENGTH);
    } else {
        for (size_t index = 0; index < sizeof RESERVED_WORDS / sizeof RESERVED_WORDS[0]; index++) {
            if (strcmp(lexer->lexeme.data, RESERVED_WORDS[index].word) == 0) {
                type = RESERVED_WORDS[index].type;
                break;
            }
        }
    }
    return make_token(lexer, type, line, column);
}

/* Number DFA: [0-9]+ (INT_LIT) or [0-9]+\.[0-9]+ (FLOAT_LIT). A '.' with no
 * digit after it, or a letter/underscore right after the number, makes a
 * malformed number; the rest of the word is consumed with it (§2.3, §2.6). */
static Token scan_number(Lexer *lexer, int line, int column)
{
    int64_t value = 0;
    int overflow = 0;
    int is_float = 0;
    int malformed = 0;
    Token token;

    while (is_digit(peek_char(lexer))) {
        int digit = advance_char(lexer) - '0';
        if (!overflow) {
            value = value * 10 + digit;
            if (value > INT32_MAX) {
                overflow = 1;
            }
        }
    }
    if (peek_char(lexer) == '.') {
        advance_char(lexer);
        is_float = 1;
        if (!is_digit(peek_char(lexer))) {
            malformed = 1;
        }
        while (is_digit(peek_char(lexer))) {
            advance_char(lexer);
        }
    }
    if (is_letter(peek_char(lexer)) || peek_char(lexer) == '_') {
        malformed = 1;
        while (is_identifier_char(peek_char(lexer))) {
            advance_char(lexer);
        }
    }

    token = make_token(lexer, is_float ? TOK_FLOAT_LIT : TOK_INT_LIT, line, column);
    if (malformed) {
        char shown[MAX_SHOWN_LEXEME + 4];
        shown_lexeme(lexer, shown);
        diag_error(PHASE_LEX, line, column, "malformed number '%s'", shown);
    } else if (is_float) {
        double number = strtod(token.lexeme, NULL);
        if (isinf(number)) {
            diag_error(PHASE_LEX, line, column, "float literal out of range");
            number = 0.0;
        }
        token.value.float_value = number;
    } else if (overflow) {
        diag_error(PHASE_LEX, line, column, "integer literal out of range (maximum is 2147483647)");
    } else {
        token.value.int_value = (int32_t)value;
    }
    return token;
}

/* Char-literal DFA: ' (char | \escape) ' (§2.6). */
static Token scan_char(Lexer *lexer, int line, int column)
{
    int value = 0;
    int character;
    Token token;

    advance_char(lexer); /* opening quote */
    character = peek_char(lexer);
    if (character == '\'') {
        advance_char(lexer);
        diag_error(PHASE_LEX, line, column, "empty character literal");
        return make_token(lexer, TOK_CHAR_LIT, line, column);
    }
    if (character == '\n' || character == END_OF_INPUT) {
        diag_error(PHASE_LEX, line, column, "unterminated character literal");
        return make_token(lexer, TOK_CHAR_LIT, line, column);
    }
    if (character == '\\') {
        int escape_line = lexer->line;
        int escape_column = lexer->column;
        advance_char(lexer);
        character = peek_char(lexer);
        if (character == '\n' || character == END_OF_INPUT) {
            diag_error(PHASE_LEX, line, column, "unterminated character literal");
            return make_token(lexer, TOK_CHAR_LIT, line, column);
        }
        advance_char(lexer);
        value = escape_value(character, 0);
        if (value < 0) {
            report_bad_escape(escape_line, escape_column, character);
            value = 0;
        }
    } else {
        value = advance_char(lexer);
    }

    if (peek_char(lexer) == '\'') {
        advance_char(lexer);
        token = make_token(lexer, TOK_CHAR_LIT, line, column);
        token.value.char_value = (unsigned char)value;
        return token;
    }
    /* More than one character, or no closing quote: skip to the closing
     * quote on this line if there is one. */
    while ((character = peek_char(lexer)) != '\'' && character != '\n' && character != END_OF_INPUT) {
        advance_char(lexer);
    }
    if (character == '\'') {
        advance_char(lexer);
        diag_error(PHASE_LEX, line, column, "multi-character character literal");
    } else {
        diag_error(PHASE_LEX, line, column, "unterminated character literal");
    }
    return make_token(lexer, TOK_CHAR_LIT, line, column);
}

/* String-literal DFA: " (char | \escape)* " on one line (§2.6). Builds the
 * decoded value alongside the raw lexeme. */
static Token scan_string(Lexer *lexer, int line, int column)
{
    StrBuf decoded;
    Token token;

    strbuf_init(&decoded);
    advance_char(lexer); /* opening quote */
    for (;;) {
        int character = peek_char(lexer);
        if (character == '"') {
            advance_char(lexer);
            break;
        }
        if (character == '\n' || character == END_OF_INPUT) {
            diag_error(PHASE_LEX, line, column, "unterminated string literal");
            break;
        }
        if (diag_limit_reached()) {
            break; /* error cap hit inside this literal: stop scanning */
        }
        if (character == '\\') {
            int escape_line = lexer->line;
            int escape_column = lexer->column;
            int value;
            advance_char(lexer);
            character = peek_char(lexer);
            if (character == '\n' || character == END_OF_INPUT) {
                continue; /* reported as unterminated on the next iteration */
            }
            advance_char(lexer);
            value = escape_value(character, 1);
            if (value < 0) {
                report_bad_escape(escape_line, escape_column, character);
                value = character;
            }
            strbuf_push(&decoded, (char)value);
        } else {
            strbuf_push(&decoded, (char)advance_char(lexer));
        }
    }
    token = make_token(lexer, TOK_STRING_LIT, line, column);
    token.string_value = strbuf_copy(&decoded);
    token.string_length = decoded.length;
    strbuf_free(&decoded);
    return token;
}

/* Two-state DFA for operators that may be followed by '=': consumes the
 * first character, then '=' too if it comes next (maximal munch). */
static TokenType one_or_two(Lexer *lexer, TokenType single, TokenType with_equals)
{
    advance_char(lexer);
    if (peek_char(lexer) == '=') {
        advance_char(lexer);
        return with_equals;
    }
    return single;
}

/* Recognizes operators and separators. Returns 0 if the character starts
 * none of them. */
static int scan_operator(Lexer *lexer, TokenType *type)
{
    switch (peek_char(lexer)) {
    case '+': *type = one_or_two(lexer, TOK_PLUS, TOK_PLUS_ASSIGN); return 1;
    case '-': *type = one_or_two(lexer, TOK_MINUS, TOK_MINUS_ASSIGN); return 1;
    case '*': *type = one_or_two(lexer, TOK_STAR, TOK_STAR_ASSIGN); return 1;
    case '/': *type = one_or_two(lexer, TOK_SLASH, TOK_SLASH_ASSIGN); return 1;
    case '%': *type = one_or_two(lexer, TOK_PERCENT, TOK_PERCENT_ASSIGN); return 1;
    case '=': *type = one_or_two(lexer, TOK_ASSIGN, TOK_EQ); return 1;
    case '<': *type = one_or_two(lexer, TOK_LT, TOK_LE); return 1;
    case '>': *type = one_or_two(lexer, TOK_GT, TOK_GE); return 1;
    case '(': *type = TOK_LPAREN; break;
    case ')': *type = TOK_RPAREN; break;
    case '[': *type = TOK_LBRACKET; break;
    case ']': *type = TOK_RBRACKET; break;
    case '{': *type = TOK_LBRACE; break;
    case '}': *type = TOK_RBRACE; break;
    case ',': *type = TOK_COMMA; break;
    case ';': *type = TOK_SEMICOLON; break;
    case ':': *type = TOK_COLON; break;
    default: return 0;
    }
    advance_char(lexer); /* single-character separator */
    return 1;
}

/* ---- Public API ---------------------------------------------------------------------- */

Lexer *lexer_create(const char *path)
{
    FILE *file = fopen(path, "rb");
    Lexer *lexer;

    if (file == NULL) {
        return NULL;
    }
    lexer = xmalloc(sizeof *lexer);
    lexer->file = file;
    lexer->line = 1;
    lexer->column = 1;
    lexer->finished = 0;
    strbuf_init(&lexer->lexeme);
    load_half(lexer, half_a(lexer));
    lexer->forward = half_a(lexer);
    return lexer;
}

/* The scanner's main loop: skip blanks and comments, then choose the DFA
 * from the first character of the next lexeme. */
Token lexer_next(Lexer *lexer)
{
    for (;;) {
        int line;
        int column;
        int character;
        TokenType type;

        if (!lexer->finished) {
            skip_whitespace_and_comments(lexer);
        }
        strbuf_clear(&lexer->lexeme);
        line = lexer->line;
        column = lexer->column;
        character = lexer->finished ? END_OF_INPUT : peek_char(lexer);

        if (character == END_OF_INPUT || diag_limit_reached()) {
            lexer->finished = 1;
            return make_token(lexer, TOK_EOF, line, column);
        }
        if (is_letter(character)) {
            return scan_identifier(lexer, line, column);
        }
        if (is_digit(character)) {
            return scan_number(lexer, line, column);
        }
        if (character == '\'') {
            return scan_char(lexer, line, column);
        }
        if (character == '"') {
            return scan_string(lexer, line, column);
        }
        if (character == '!') {
            advance_char(lexer);
            if (peek_char(lexer) == '=') {
                advance_char(lexer);
                return make_token(lexer, TOK_NE, line, column);
            }
            diag_error(PHASE_LEX, line, column, "illegal character '!'");
            continue;
        }
        if (scan_operator(lexer, &type)) {
            return make_token(lexer, type, line, column);
        }

        /* No token starts with this character: report it and skip it. */
        advance_char(lexer);
        if (character >= 32 && character < 127) {
            diag_error(PHASE_LEX, line, column, "illegal character '%c'", character);
        } else {
            diag_error(PHASE_LEX, line, column, "illegal character (byte 0x%02X)", (unsigned)character);
        }
    }
}

void lexer_destroy(Lexer *lexer)
{
    if (lexer == NULL) {
        return;
    }
    fclose(lexer->file);
    strbuf_free(&lexer->lexeme);
    free(lexer);
}
