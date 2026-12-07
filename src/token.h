/*
 * token.h — the token classes of TORQUE (LANGUAGE_SPEC.md §2.7) and the
 * Token record that the lexer hands to the parser.
 */
#ifndef TRQ_TOKEN_H
#define TRQ_TOKEN_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef enum {
    TOK_EOF,
    /* identifiers and literals */
    TOK_IDENT, TOK_INT_LIT, TOK_FLOAT_LIT, TOK_CHAR_LIT, TOK_STRING_LIT,
    /* the 27 reserved words (§2.4); KW_FIRST..KW_LAST must stay contiguous */
    TOK_KW_RPM, TOK_KW_FUEL, TOK_KW_CAR, TOK_KW_CONVOY, TOK_KW_IGNITION,
    TOK_KW_NEUTRAL, TOK_KW_BOLTED, TOK_KW_ON, TOK_KW_OFF,
    TOK_KW_ENGINE, TOK_KW_EXHAUST, TOK_KW_IGNITE,
    TOK_KW_STEER, TOK_KW_DETOUR,
    TOK_KW_GEARBOX, TOK_KW_GEAR, TOK_KW_IDLE,
    TOK_KW_LAPS, TOK_KW_CRUISE, TOK_KW_REV, TOK_KW_BRAKE, TOK_KW_BYPASS,
    TOK_KW_HONK, TOK_KW_REFUEL,
    TOK_KW_AND, TOK_KW_OR, TOK_KW_NOT,
    /* arithmetic operators */
    TOK_PLUS, TOK_MINUS, TOK_STAR, TOK_SLASH, TOK_PERCENT,
    /* assignment operators */
    TOK_ASSIGN, TOK_PLUS_ASSIGN, TOK_MINUS_ASSIGN, TOK_STAR_ASSIGN,
    TOK_SLASH_ASSIGN, TOK_PERCENT_ASSIGN,
    /* relational operators */
    TOK_EQ, TOK_NE, TOK_LT, TOK_LE, TOK_GT, TOK_GE,
    /* separators */
    TOK_LPAREN, TOK_RPAREN, TOK_LBRACKET, TOK_RBRACKET, TOK_LBRACE, TOK_RBRACE,
    TOK_COMMA, TOK_SEMICOLON, TOK_COLON,
    TOK_COUNT /* number of token types, not a real token */
} TokenType;

#define TOK_KW_FIRST TOK_KW_RPM
#define TOK_KW_LAST TOK_KW_NOT

/* One token. lexeme and string_value are heap strings owned by the token
 * (free them with token_free). */
typedef struct {
    TokenType type;
    char *lexeme;  /* exact source text, e.g. "30", "'\n'", "\"hi\"" */
    size_t lexeme_length; /* bytes in lexeme (a literal may contain NUL bytes) */
    int line;      /* position of the first character (1-based) */
    int column;
    union {        /* the literal's value, for INT/FLOAT/CHAR literals */
        int32_t int_value;
        double float_value;
        unsigned char char_value;
    } value;
    char *string_value;  /* STRING_LIT: text with escapes decoded; else NULL */
    size_t string_length;
} Token;

const char *token_type_name(TokenType type);
/* The type as written in error messages: "';'", "'steer'", "identifier". */
const char *token_type_text(TokenType type);
void token_print(const Token *token, FILE *out);
void token_free(Token *token);

#endif
