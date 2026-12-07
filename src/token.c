/*
 * token.c — names and printing of tokens (used by `trqc --tokens`).
 */
#include "token.h"

#include <stdlib.h>

/* Printable name of every TokenType, in enum order. */
static const char *const TOKEN_NAMES[] = {
    "EOF",
    "IDENT", "INT_LIT", "FLOAT_LIT", "CHAR_LIT", "STRING_LIT",
    "KW_RPM", "KW_FUEL", "KW_CAR", "KW_CONVOY", "KW_IGNITION",
    "KW_NEUTRAL", "KW_BOLTED", "KW_ON", "KW_OFF",
    "KW_ENGINE", "KW_EXHAUST", "KW_IGNITE",
    "KW_STEER", "KW_DETOUR",
    "KW_GEARBOX", "KW_GEAR", "KW_IDLE",
    "KW_LAPS", "KW_CRUISE", "KW_REV", "KW_BRAKE", "KW_BYPASS",
    "KW_HONK", "KW_REFUEL",
    "KW_AND", "KW_OR", "KW_NOT",
    "PLUS", "MINUS", "STAR", "SLASH", "PERCENT",
    "ASSIGN", "PLUS_ASSIGN", "MINUS_ASSIGN", "STAR_ASSIGN",
    "SLASH_ASSIGN", "PERCENT_ASSIGN",
    "EQ", "NE", "LT", "LE", "GT", "GE",
    "LPAREN", "RPAREN", "LBRACKET", "RBRACKET", "LBRACE", "RBRACE",
    "COMMA", "SEMICOLON", "COLON",
};

/* Compile-time check: exactly one name per TokenType. */
_Static_assert(sizeof TOKEN_NAMES / sizeof TOKEN_NAMES[0] == TOK_COUNT,
               "TOKEN_NAMES must have one entry per TokenType");

/* How each TokenType is named in syntax-error messages ("expected ';'"),
 * in enum order. */
static const char *const TOKEN_TEXTS[] = {
    "end of file",
    "identifier", "integer literal", "float literal", "character literal", "string literal",
    "'rpm'", "'fuel'", "'car'", "'convoy'", "'ignition'",
    "'neutral'", "'bolted'", "'on'", "'off'",
    "'engine'", "'exhaust'", "'ignite'",
    "'steer'", "'detour'",
    "'gearbox'", "'gear'", "'idle'",
    "'laps'", "'cruise'", "'rev'", "'brake'", "'bypass'",
    "'honk'", "'refuel'",
    "'and'", "'or'", "'not'",
    "'+'", "'-'", "'*'", "'/'", "'%'",
    "'='", "'+='", "'-='", "'*='",
    "'/='", "'%='",
    "'=='", "'!='", "'<'", "'<='", "'>'", "'>='",
    "'('", "')'", "'['", "']'", "'{'", "'}'",
    "','", "';'", "':'",
};

_Static_assert(sizeof TOKEN_TEXTS / sizeof TOKEN_TEXTS[0] == TOK_COUNT,
               "TOKEN_TEXTS must have one entry per TokenType");

const char *token_type_text(TokenType type)
{
    if ((int)type < 0 || (int)type >= (int)TOK_COUNT) {
        return "?";
    }
    return TOKEN_TEXTS[type];
}

/* Writes the lexeme so that every byte is visible: printable ASCII as is,
 * anything else (tab, CR, NUL, bytes >= 0x80) as \xHH. */
static void print_lexeme(const Token *token, FILE *out)
{
    for (size_t index = 0; index < token->lexeme_length; index++) {
        unsigned char byte = (unsigned char)token->lexeme[index];
        if (byte >= 32 && byte < 127) {
            fputc(byte, out);
        } else {
            fprintf(out, "\\x%02X", (unsigned)byte);
        }
    }
}

const char *token_type_name(TokenType type)
{
    if ((int)type < 0 || (int)type >= (int)TOK_COUNT) {
        return "?";
    }
    return TOKEN_NAMES[type];
}

/* Prints one line:  line:col  TYPE  lexeme  [value]
 * Literals also show their value: the number, the char code, or the decoded
 * string length. Non-printable bytes in the lexeme are shown as \xHH. */
void token_print(const Token *token, FILE *out)
{
    char position[32];
    snprintf(position, sizeof position, "%d:%d", token->line, token->column);

    if (token->lexeme == NULL || token->lexeme_length == 0) {
        fprintf(out, "%-9s %s\n", position, token_type_name(token->type));
        return;
    }
    fprintf(out, "%-9s %-15s ", position, token_type_name(token->type));
    print_lexeme(token, out);
    switch (token->type) {
    case TOK_INT_LIT:
        fprintf(out, "  = %ld", (long)token->value.int_value);
        break;
    case TOK_FLOAT_LIT:
        fprintf(out, "  = %g", token->value.float_value);
        break;
    case TOK_CHAR_LIT:
        fprintf(out, "  = %d", (int)token->value.char_value);
        break;
    case TOK_STRING_LIT:
        fprintf(out, "  (length %lu)", (unsigned long)token->string_length);
        break;
    default:
        break;
    }
    fputc('\n', out);
}

void token_free(Token *token)
{
    free(token->lexeme);
    free(token->string_value);
    token->lexeme = NULL;
    token->string_value = NULL;
}
