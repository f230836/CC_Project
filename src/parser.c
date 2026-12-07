/*
 * parser.c — Phase 3: recursive-descent parser for TORQUE (LL(1)).
 *
 * Each parse_* function implements one non-terminal of docs/grammar.bnf
 * PART C; its comment repeats the rule. The current token (one token of
 * lookahead) selects the production: this works because the grammar is
 * LL(1), so the predict sets of a non-terminal's alternatives are disjoint.
 * Tail-recursive list rules such as <stmt_list> ::= <stmt> <stmt_list> | ε
 * are written as loops.
 *
 * Error handling (docs/phase3_parser.md §7):
 *  - panic mode: after a syntax error the parser sets `panicking`. While it
 *    is set no error is reported, no token is matched and every loop stops,
 *    so the parse functions return quickly up to the nearest statement list
 *    (or the top level), which skips tokens up to a synchronizing token and
 *    clears the flag;
 *  - phrase-level: a missing ';' at the end of a line (or before '}') and a
 *    missing ')' before '{' are reported and then treated as present.
 */
#include "parser.h"

#include "diag.h"
#include "util.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* Longest lexeme shown in an error message before it is cut with "...". */
#define MESSAGE_LEXEME_MAX 24

typedef struct {
    Lexer *lexer;
    Token current;          /* the lookahead token */
    TokenType previous_type;/* the last consumed token: its type, its line */
    int previous_line;      /* and the column just after it */
    int previous_end_column;/* (for "expected ';' after" and recovery) */
    char previous_text[MESSAGE_LEXEME_MAX + 4];
    int panicking;          /* panic mode: an error was reported, not yet synchronized */
    int nesting;            /* current nesting depth (PARSER_MAX_NESTING) */
    long consumed;          /* tokens consumed so far (to guarantee progress) */
    int open_parens;        /* '(' consumed and not yet closed (for recovery) */
    int in_for_header;      /* inside "laps ( … )", where ';' separates parts */
    int in_init_list;       /* inside an array initializer "= { … }" */
    FILE *trace;            /* --parse-trace output, or NULL */
    int trace_depth;        /* indentation of the trace */
} Parser;

/* ---- token text for messages ------------------------------------------------ */

/* Copies at most MESSAGE_LEXEME_MAX bytes of the lexeme into out (which
 * needs MESSAGE_LEXEME_MAX + 4 bytes), "..." if cut, '?' for unprintables. */
static void shorten_lexeme(const Token *token, char *out)
{
    size_t length = token->lexeme == NULL ? 0 : token->lexeme_length;
    size_t keep = length > MESSAGE_LEXEME_MAX ? MESSAGE_LEXEME_MAX : length;
    for (size_t index = 0; index < keep; index++) {
        unsigned char byte = (unsigned char)token->lexeme[index];
        out[index] = (byte >= 32 && byte < 127) ? (char)byte : '?';
    }
    strcpy(out + keep, length > keep ? "..." : "");
}

/* Describes a token for "found ...": 'lexeme', or "end of file". */
static void describe_token(const Token *token, char *out, size_t size)
{
    char lexeme[MESSAGE_LEXEME_MAX + 4];
    if (token->type == TOK_EOF) {
        snprintf(out, size, "end of file");
        return;
    }
    shorten_lexeme(token, lexeme);
    snprintf(out, size, "'%s'", lexeme);
}

/* ---- the parse trace (--parse-trace) ---------------------------------------- */

static void trace_indent(const Parser *parser)
{
    for (int level = 0; level < parser->trace_depth; level++) {
        fputs("  ", parser->trace);
    }
}

/* Prints one trace line at the current depth (nothing while panicking). */
static void trace_line(const Parser *parser, const char *format, ...)
{
    va_list args;
    if (parser->trace == NULL || parser->panicking) {
        return;
    }
    trace_indent(parser);
    va_start(args, format);
    vfprintf(parser->trace, format, args);
    va_end(args);
    fputc('\n', parser->trace);
}

/* Prints the production chosen for a non-terminal, with the lookahead token
 * that selected it (the LL(1) decision). */
static void trace_vrule(const Parser *parser, const char *format, va_list args)
{
    char next[MESSAGE_LEXEME_MAX + 16];
    if (parser->trace == NULL || parser->panicking) {
        return;
    }
    trace_indent(parser);
    vfprintf(parser->trace, format, args);
    describe_token(&parser->current, next, sizeof next);
    fprintf(parser->trace, "    [next %s %d:%d]\n", next, parser->current.line, parser->current.column);
}

/* A production with nothing to expand below it (ε or terminals only). */
static void trace_rule(const Parser *parser, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    trace_vrule(parser, format, args);
    va_end(args);
}

/* A production whose non-terminals are traced one level deeper; must be
 * paired with trace_leave. */
static void trace_enter(Parser *parser, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    trace_vrule(parser, format, args);
    va_end(args);
    parser->trace_depth++;
}

static void trace_leave(Parser *parser)
{
    parser->trace_depth--;
}

/* ---- tokens ------------------------------------------------------------------- */

/* Consumes the lookahead token and returns it; the caller owns it. Also
 * remembers where it ended, for messages about a missing token after it. */
static Token consume(Parser *parser)
{
    Token token = parser->current;
    char text[MESSAGE_LEXEME_MAX + 16];
    parser->previous_type = token.type;
    parser->previous_line = token.line;
    parser->previous_end_column = token.column + (int)token.lexeme_length;
    shorten_lexeme(&token, parser->previous_text);
    if (parser->trace != NULL && !parser->panicking) {
        describe_token(&token, text, sizeof text);
        trace_indent(parser);
        fprintf(parser->trace, "match %s %s %d:%d\n", token_type_name(token.type), text,
                token.line, token.column);
    }
    parser->current = lexer_next(parser->lexer);
    parser->consumed++;
    if (token.type == TOK_LPAREN) {
        parser->open_parens++;
    } else if (token.type == TOK_RPAREN && parser->open_parens > 0) {
        parser->open_parens--;
    }
    return token;
}

static void skip_token(Parser *parser)
{
    Token token = consume(parser);
    token_free(&token);
}

/* True if the lookahead has this type. While panicking it is always false,
 * so that no optional part is parsed and every loop stops. */
static int check(const Parser *parser, TokenType type)
{
    return !parser->panicking && parser->current.type == type;
}

static int is_type_token(TokenType type)
{
    return type == TOK_KW_RPM || type == TOK_KW_FUEL || type == TOK_KW_CAR
        || type == TOK_KW_CONVOY || type == TOK_KW_IGNITION;
}

static int check_type(const Parser *parser)
{
    return !parser->panicking && is_type_token(parser->current.type);
}

/* FIRST(<stmt>). */
static int starts_statement(TokenType type)
{
    switch (type) {
    case TOK_KW_BOLTED: case TOK_KW_RPM: case TOK_KW_FUEL: case TOK_KW_CAR:
    case TOK_KW_CONVOY: case TOK_KW_IGNITION: case TOK_IDENT:
    case TOK_KW_STEER: case TOK_KW_GEARBOX: case TOK_KW_LAPS: case TOK_KW_CRUISE:
    case TOK_KW_REV: case TOK_KW_BRAKE: case TOK_KW_BYPASS: case TOK_KW_EXHAUST:
    case TOK_KW_HONK: case TOK_KW_REFUEL:
        return 1;
    default:
        return 0;
    }
}

/* FIRST(<expr>). */
static int starts_expression(TokenType type)
{
    switch (type) {
    case TOK_IDENT: case TOK_INT_LIT: case TOK_FLOAT_LIT: case TOK_CHAR_LIT:
    case TOK_STRING_LIT: case TOK_KW_ON: case TOK_KW_OFF: case TOK_LPAREN:
    case TOK_MINUS: case TOK_KW_NOT: case TOK_KW_RPM: case TOK_KW_FUEL:
    case TOK_KW_CAR:
        return 1;
    default:
        return 0;
    }
}

/* Tokens at which a statement list ends: FOLLOW(<stmt_list>) = { } gear idle },
 * plus end of file and 'engine' (a missing '}' before the next function). */
static int ends_statement_list(TokenType type)
{
    return type == TOK_RBRACE || type == TOK_EOF || type == TOK_KW_GEAR
        || type == TOK_KW_IDLE || type == TOK_KW_ENGINE;
}

/* ---- errors --------------------------------------------------------------------- */

/* Reports a syntax error at line:column, unless one is already being
 * recovered from (panic mode suppresses cascades of follow-on errors). */
static void syntax_error_at(const Parser *parser, int line, int column, const char *format, ...)
{
    char message[256];
    va_list args;
    if (parser->panicking) {
        return;
    }
    va_start(args, format);
    vsnprintf(message, sizeof message, format, args);
    va_end(args);
    diag_error(PHASE_SYN, line, column, "%s", message);
}

/* "expected X, found Y" at the lookahead token, then panic mode. */
static void error_unexpected(Parser *parser, const char *expected)
{
    char found[MESSAGE_LEXEME_MAX + 16];
    describe_token(&parser->current, found, sizeof found);
    syntax_error_at(parser, parser->current.line, parser->current.column,
                    "expected %s, found %s", expected, found);
    parser->panicking = 1;
}

/* Matches one terminal. On a mismatch it reports the error and then either
 * acts as if the token had been there (phrase-level recovery: ';' missing
 * at the end of a line or before '}', ')' missing before '{'), or enters
 * panic mode. Returns 1 only if the token was really there. */
static int expect(Parser *parser, TokenType type)
{
    if (parser->panicking) {
        return 0;
    }
    if (parser->current.type == type) {
        skip_token(parser);
        return 1;
    }
    if (type == TOK_SEMICOLON
        && (parser->current.line > parser->previous_line || parser->current.type == TOK_RBRACE
            || parser->current.type == TOK_EOF)) {
        syntax_error_at(parser, parser->previous_line, parser->previous_end_column,
                        "expected ';' after '%s'", parser->previous_text);
        trace_line(parser, "recovery: missing ';' inserted");
        return 0;
    }
    if (type == TOK_RPAREN && parser->current.type == TOK_LBRACE) {
        syntax_error_at(parser, parser->current.line, parser->current.column, "expected ')' before '{'");
        trace_line(parser, "recovery: missing ')' inserted");
        if (parser->open_parens > 0) {
            parser->open_parens--; /* the inserted ')' closes one '(' */
        }
        return 0;
    }
    error_unexpected(parser, token_type_text(type));
    return 0;
}

/* Matches a name token (IDENT) and returns its text as a new heap string.
 * After an error it returns "<error>" so the tree stays well formed. */
static char *expect_name(Parser *parser)
{
    if (check(parser, TOK_IDENT)) {
        Token token = consume(parser);
        char *name = token.lexeme;
        token.lexeme = NULL;
        token_free(&token);
        return name;
    }
    expect(parser, TOK_IDENT);
    return xstrdup("<error>");
}

/* Counts one more level of nesting; past PARSER_MAX_NESTING it reports an
 * error and returns 0 (the caller must then not call leave_nesting). */
static int enter_nesting(Parser *parser)
{
    if (parser->nesting >= PARSER_MAX_NESTING) {
        syntax_error_at(parser, parser->current.line, parser->current.column,
                        "nesting too deep (more than %d levels of blocks, gearboxes, parentheses or operators)",
                        PARSER_MAX_NESTING);
        parser->panicking = 1;
        return 0;
    }
    parser->nesting++;
    return 1;
}

static void leave_nesting(Parser *parser)
{
    parser->nesting--;
}

/* ---- panic-mode synchronization ----------------------------------------------- */

static int is_statement_sync_token(TokenType type)
{
    return (starts_statement(type) && type != TOK_IDENT) || type == TOK_KW_GEAR
        || type == TOK_KW_IDLE || type == TOK_KW_ENGINE;
}

static void trace_recovery(const Parser *parser, int skipped)
{
    char next[MESSAGE_LEXEME_MAX + 16];
    if (parser->trace == NULL) {
        return;
    }
    describe_token(&parser->current, next, sizeof next);
    trace_indent(parser);
    fprintf(parser->trace, "recovery: skipped %d token%s, resuming at %s %d:%d\n", skipped,
            skipped == 1 ? "" : "s", next, parser->current.line, parser->current.column);
}

/* Panic gear inside a statement list: skip tokens until
 *  - a ';' (consumed: the broken statement ends there), or
 *  - a '}' or a keyword that starts a statement or clause (not consumed).
 * A '{' … '}' group is skipped as a whole, together with any 'detour' branch
 * that follows it, so a broken steer/loop header does not leave its body
 * behind to be parsed as statements of the enclosing list.
 * At 'engine' or end of file the panic stays on: the list ends, and the
 * enclosing blocks do not report their missing '}' again.
 * First, if the error happened inside parentheses that the broken
 * statement opened (more open than paren_floor), the rest of that
 * parenthesized part is skipped up to its ')', so keywords inside it (such
 * as 'bolted' in a laps header) are not mistaken for statements. This
 * skip stops at '{', '}' and, except inside a laps header (where ';'
 * separates the three parts), at ';'. */
static void synchronize_statement(Parser *parser, int paren_floor)
{
    int depth = 0;
    int skipped = 0;
    if (parser->in_init_list) {
        /* the error is inside "= { … }": skip past its '}' (it is not a
         * block's end), stopping at ';' if the '}' is missing */
        while (parser->current.type != TOK_EOF && parser->current.type != TOK_SEMICOLON) {
            TokenType type = parser->current.type;
            skip_token(parser);
            skipped++;
            if (type == TOK_RBRACE) {
                break;
            }
        }
        parser->in_init_list = 0;
    }
    while (parser->open_parens > paren_floor) {
        TokenType type = parser->current.type;
        if (type == TOK_EOF || type == TOK_LBRACE || type == TOK_RBRACE
            || (type == TOK_SEMICOLON && !parser->in_for_header)) {
            break;
        }
        skip_token(parser);
        skipped++;
    }
    parser->open_parens = paren_floor;
    parser->in_for_header = 0;
    for (;;) {
        TokenType type = parser->current.type;
        if (type == TOK_EOF) {
            break;
        }
        if (depth == 0) {
            if (type == TOK_SEMICOLON) {
                skip_token(parser);
                skipped++;
                break;
            }
            /* an 'steer' right after 'detour' continues the broken else-if
             * chain, so it is skipped too (one error per chain) */
            if (type == TOK_RBRACE || (is_statement_sync_token(type)
                                       && !(type == TOK_KW_STEER && parser->previous_type == TOK_KW_DETOUR))) {
                break;
            }
        }
        if (type == TOK_LBRACE) {
            depth++;
        } else if (type == TOK_RBRACE) {
            depth--;
        }
        skip_token(parser);
        skipped++;
        if (type == TOK_RBRACE && depth == 0 && parser->current.type != TOK_KW_DETOUR) {
            if (parser->current.type == TOK_SEMICOLON) {
                skip_token(parser); /* "= { … };": the ';' belongs to the broken statement */
                skipped++;
            }
            break;
        }
    }
    trace_recovery(parser, skipped);
    if (parser->current.type != TOK_EOF && parser->current.type != TOK_KW_ENGINE) {
        parser->panicking = 0;
    }
}

/* Panic gear inside a gearbox after a broken clause head: skip to the next
 * 'gear', 'idle' or the gearbox's '}' (balanced braces skipped whole).
 * At 'engine' or end of file (the gearbox's '}' is missing) panic mode
 * stays on, so the enclosing blocks do not report the same '}' again. */
static void synchronize_clause(Parser *parser)
{
    int depth = 0;
    int skipped = 0;
    for (;;) {
        TokenType type = parser->current.type;
        if (type == TOK_EOF) {
            break;
        }
        if (depth == 0 && (type == TOK_KW_GEAR || type == TOK_KW_IDLE || type == TOK_RBRACE
                           || type == TOK_KW_ENGINE)) {
            break;
        }
        if (type == TOK_LBRACE) {
            depth++;
        } else if (type == TOK_RBRACE) {
            depth--;
        }
        skip_token(parser);
        skipped++;
    }
    trace_recovery(parser, skipped);
    if (parser->current.type != TOK_EOF && parser->current.type != TOK_KW_ENGINE) {
        parser->panicking = 0;
    }
}

/* Panic gear at the top level: skip to the next 'engine', or to a type or
 * 'bolted' that follows a ';' or '}' (the start of the next global
 * declaration). Brace groups are skipped whole, so a function whose header
 * is broken is skipped together with its body. */
static void synchronize_top_level(Parser *parser)
{
    int depth = 0;
    int skipped = 0;
    TokenType last_skipped = TOK_EOF;
    for (;;) {
        TokenType type = parser->current.type;
        if (type == TOK_EOF) {
            break;
        }
        if (depth == 0) {
            if (type == TOK_KW_ENGINE) {
                break;
            }
            if ((type == TOK_KW_BOLTED || is_type_token(type))
                && (last_skipped == TOK_SEMICOLON || last_skipped == TOK_RBRACE)) {
                break;
            }
        }
        if (type == TOK_LBRACE) {
            depth++;
        } else if (type == TOK_RBRACE && depth > 0) {
            depth--;
        }
        skip_token(parser);
        skipped++;
        last_skipped = type;
    }
    trace_recovery(parser, skipped);
    parser->open_parens = 0;
    parser->in_for_header = 0;
    parser->in_init_list = 0;
    parser->panicking = 0;
}

/* ---- forward declarations ----------------------------------------------------- */

static Node *parse_expr(Parser *parser);
static Node *parse_block(Parser *parser);
static Node *parse_if(Parser *parser);
static void parse_stmt_list(Parser *parser, NodeList *list);
static Node *parse_stmt(Parser *parser);

/* ---- types and names ---------------------------------------------------------- */

static BaseType type_of_token(TokenType type)
{
    switch (type) {
    case TOK_KW_FUEL: return TYPE_FUEL;
    case TOK_KW_CAR: return TYPE_CAR;
    case TOK_KW_CONVOY: return TYPE_CONVOY;
    case TOK_KW_IGNITION: return TYPE_IGNITION;
    case TOK_KW_NEUTRAL: return TYPE_NEUTRAL;
    default: return TYPE_RPM;
    }
}

/* <type> ::= "rpm" | "fuel" | "car" | "convoy" | "ignition" */
static BaseType parse_type(Parser *parser)
{
    if (check_type(parser)) {
        BaseType type = type_of_token(parser->current.type);
        trace_rule(parser, "<type> ::= \"%s\"", ast_type_name(type));
        skip_token(parser);
        return type;
    }
    error_unexpected(parser, "a type ('rpm', 'fuel', 'car', 'convoy' or 'ignition')");
    return TYPE_RPM;
}

/* <ret_type> ::= <type> | "neutral" */
static BaseType parse_ret_type(Parser *parser)
{
    BaseType type;
    if (check(parser, TOK_KW_NEUTRAL)) {
        trace_rule(parser, "<ret_type> ::= \"neutral\"");
        skip_token(parser);
        return TYPE_NEUTRAL;
    }
    if (!check_type(parser)) {
        error_unexpected(parser, "a return type (a type or 'neutral')");
        return TYPE_NEUTRAL;
    }
    trace_enter(parser, "<ret_type> ::= <type>");
    type = parse_type(parser);
    trace_leave(parser);
    return type;
}

/* <func_name> ::= IDENT | "ignite" */
static char *parse_func_name(Parser *parser)
{
    if (check(parser, TOK_KW_IGNITE)) {
        trace_rule(parser, "<func_name> ::= \"ignite\"");
        skip_token(parser);
        return xstrdup("ignite");
    }
    if (check(parser, TOK_IDENT)) {
        trace_rule(parser, "<func_name> ::= IDENT");
        return expect_name(parser);
    }
    error_unexpected(parser, "a function name");
    return xstrdup("<error>");
}

/* ---- expressions ------------------------------------------------------------------ */

/* One row of the binary-operator table used by precedence climbing.
 * Levels (higher binds tighter) follow LANGUAGE_SPEC.md §4.1:
 *   1 or · 2 and · 3 == != · 4 < <= > >= · 5 + - · 6 * / %
 * Levels 3 and 4 are non-associative (a < b < c is a syntax error). */
typedef struct {
    TokenType token;
    Operator op;
    int level;
    int non_associative;
} BinaryOperatorInfo;

static const BinaryOperatorInfo BINARY_OPERATORS[] = {
    { TOK_KW_OR, OP_OR, 1, 0 },
    { TOK_KW_AND, OP_AND, 2, 0 },
    { TOK_EQ, OP_EQ, 3, 1 }, { TOK_NE, OP_NE, 3, 1 },
    { TOK_LT, OP_LT, 4, 1 }, { TOK_LE, OP_LE, 4, 1 }, { TOK_GT, OP_GT, 4, 1 }, { TOK_GE, OP_GE, 4, 1 },
    { TOK_PLUS, OP_ADD, 5, 0 }, { TOK_MINUS, OP_SUB, 5, 0 },
    { TOK_STAR, OP_MUL, 6, 0 }, { TOK_SLASH, OP_DIV, 6, 0 }, { TOK_PERCENT, OP_MOD, 6, 0 },
};

#define LOWEST_LEVEL 1

static const BinaryOperatorInfo *find_binary_operator(TokenType type)
{
    for (size_t index = 0; index < sizeof BINARY_OPERATORS / sizeof BINARY_OPERATORS[0]; index++) {
        if (BINARY_OPERATORS[index].token == type) {
            return &BINARY_OPERATORS[index];
        }
    }
    return NULL;
}

/* "(" <args> ")" after a function name, building a NODE_CALL.
 * <args> ::= <expr_list> | ε */
static void parse_expr_list(Parser *parser, NodeList *list);

static Node *parse_call_rest(Parser *parser, char *name, int line, int column)
{
    Node *call = ast_new(NODE_CALL, line, column);
    call->as.call.name = name;
    expect(parser, TOK_LPAREN);
    if (check(parser, TOK_RPAREN)) {
        trace_rule(parser, "<args> ::= ε");
    } else {
        trace_enter(parser, "<args> ::= <expr_list>");
        parse_expr_list(parser, &call->as.call.args);
        trace_leave(parser);
    }
    expect(parser, TOK_RPAREN);
    return call;
}

/* Builds a literal node from the token, taking over a string's text. */
static Node *make_literal(Token *token)
{
    Node *node;
    switch (token->type) {
    case TOK_INT_LIT:
        node = ast_new(NODE_INT_LIT, token->line, token->column);
        node->as.int_value = token->value.int_value;
        break;
    case TOK_FLOAT_LIT:
        node = ast_new(NODE_FLOAT_LIT, token->line, token->column);
        node->as.float_value = token->value.float_value;
        break;
    case TOK_CHAR_LIT:
        node = ast_new(NODE_CHAR_LIT, token->line, token->column);
        node->as.char_value = token->value.char_value;
        break;
    case TOK_STRING_LIT:
        node = ast_new(NODE_STRING_LIT, token->line, token->column);
        if (token->string_value != NULL) {
            node->as.string.text = token->string_value;
            node->as.string.length = token->string_length;
            token->string_value = NULL;
        } else {
            node->as.string.text = xstrdup("");
        }
        break;
    default: /* on / off */
        node = ast_new(NODE_BOOL_LIT, token->line, token->column);
        node->as.bool_value = (token->type == TOK_KW_ON);
        break;
    }
    return node;
}

/* <primary>      ::= IDENT <ident_suffix> | <cast_type> "(" <expr> ")"
 *                  | "(" <expr> ")" | <literal>
 * <ident_suffix> ::= "[" <expr> "]" | "(" <args> ")" | ε
 * <cast_type>    ::= "rpm" | "fuel" | "car"
 * <literal>      ::= INT_LIT | FLOAT_LIT | CHAR_LIT | STRING_LIT | "on" | "off"
 * Parentheses only group: "(" <expr> ")" returns the inner node. */
static Node *parse_primary(Parser *parser)
{
    Node *node = NULL;
    int line = parser->current.line;
    int column = parser->current.column;

    if (parser->panicking) {
        return ast_new(NODE_ERROR, line, column);
    }
    switch (parser->current.type) {
    case TOK_IDENT: {
        char *name;
        trace_enter(parser, "<primary> ::= IDENT <ident_suffix>");
        name = expect_name(parser);
        if (check(parser, TOK_LBRACKET)) {
            trace_enter(parser, "<ident_suffix> ::= \"[\" <expr> \"]\"");
            skip_token(parser);
            node = ast_new(NODE_INDEX, line, column);
            node->as.index.name = name;
            node->as.index.index = parse_expr(parser);
            expect(parser, TOK_RBRACKET);
            trace_leave(parser);
        } else if (check(parser, TOK_LPAREN)) {
            trace_enter(parser, "<ident_suffix> ::= \"(\" <args> \")\"");
            node = parse_call_rest(parser, name, line, column);
            trace_leave(parser);
        } else {
            trace_rule(parser, "<ident_suffix> ::= ε");
            node = ast_new(NODE_VAR_REF, line, column);
            node->as.var_ref.name = name;
        }
        trace_leave(parser);
        break;
    }
    case TOK_KW_RPM:
    case TOK_KW_FUEL:
    case TOK_KW_CAR:
        trace_enter(parser, "<primary> ::= <cast_type> \"(\" <expr> \")\"");
        node = ast_new(NODE_CAST, line, column);
        node->as.cast.target_type = type_of_token(parser->current.type);
        trace_rule(parser, "<cast_type> ::= \"%s\"", ast_type_name(node->as.cast.target_type));
        skip_token(parser);
        expect(parser, TOK_LPAREN);
        node->as.cast.operand = parse_expr(parser);
        expect(parser, TOK_RPAREN);
        trace_leave(parser);
        break;
    case TOK_LPAREN:
        trace_enter(parser, "<primary> ::= \"(\" <expr> \")\"");
        skip_token(parser);
        node = parse_expr(parser);
        expect(parser, TOK_RPAREN);
        trace_leave(parser);
        break;
    case TOK_INT_LIT:
    case TOK_FLOAT_LIT:
    case TOK_CHAR_LIT:
    case TOK_STRING_LIT:
    case TOK_KW_ON:
    case TOK_KW_OFF: {
        Token token;
        trace_enter(parser, "<primary> ::= <literal>");
        trace_rule(parser, "<literal> ::= %s", parser->current.type == TOK_KW_ON ? "\"on\""
                   : parser->current.type == TOK_KW_OFF ? "\"off\"" : token_type_name(parser->current.type));
        token = consume(parser);
        node = make_literal(&token);
        token_free(&token);
        trace_leave(parser);
        break;
    }
    default:
        error_unexpected(parser, "an expression");
        node = ast_new(NODE_ERROR, line, column);
        if (is_type_token(parser->current.type) || parser->current.type == TOK_KW_NEUTRAL) {
            /* "convoy(…)", "ignition(…)": not a cast type. The keyword is
             * skipped so that recovery does not resume at it as if it
             * started a declaration (that would report a second error). */
            skip_token(parser);
        }
        break;
    }
    return node;
}

/* <unary_expr> ::= "-" <unary_expr> | "not" <unary_expr> | <primary>
 * Right-associative by construction: - - x is -( -x ). */
static Node *parse_unary(Parser *parser)
{
    Node *node;
    if (check(parser, TOK_MINUS) || check(parser, TOK_KW_NOT)) {
        Token token;
        int is_not = (parser->current.type == TOK_KW_NOT);
        if (!enter_nesting(parser)) {
            return ast_new(NODE_ERROR, parser->current.line, parser->current.column);
        }
        trace_enter(parser, "<unary_expr> ::= \"%s\" <unary_expr>", is_not ? "not" : "-");
        token = consume(parser);
        node = ast_new(NODE_UNARY, token.line, token.column);
        node->as.unary.op = is_not ? OP_NOT : OP_NEG;
        token_free(&token);
        node->as.unary.operand = parse_unary(parser);
        trace_leave(parser);
        leave_nesting(parser);
        return node;
    }
    trace_enter(parser, "<unary_expr> ::= <primary>");
    node = parse_primary(parser);
    trace_leave(parser);
    return node;
}

/* Precedence climbing (replaces <or_expr> … <mul_expr> and their _tail
 * rules, and builds the same trees): parse one operand, then, while the
 * next token is a binary operator of level >= min_level, consume it and
 * parse its right operand with min_level = level + 1. Using level + 1 makes
 * equal-level operators group to the left: a - b - c is (a - b) - c.
 * For the non-associative levels a second operator of the same level right
 * after the first is reported (a < b < c), then parsed as if grouped left
 * so that parsing can continue without panic mode. */
static Node *parse_binary(Parser *parser, int min_level)
{
    Node *left;
    int chained_level = 0;            /* level of the non-associative operator just used */
    const char *chained_text = "";
    int spine = 0;                    /* operators folded into the left spine so far */

    trace_enter(parser, "climb: operand, then operators of level >= %d", min_level);
    left = parse_unary(parser);
    for (;;) {
        const BinaryOperatorInfo *info;
        Token op_token;
        Node *binary;
        if (parser->panicking) {
            break;
        }
        info = find_binary_operator(parser->current.type);
        if (info == NULL || info->level < min_level) {
            break;
        }
        if (info->non_associative && info->level == chained_level) {
            char found[MESSAGE_LEXEME_MAX + 16];
            describe_token(&parser->current, found, sizeof found);
            syntax_error_at(parser, parser->current.line, parser->current.column,
                            "comparisons cannot be chained: %s after '%s' (use 'and' to combine them)",
                            found, chained_text);
        }
        /* each operator makes the tree one level deeper, so it counts as a
         * nesting level: later phases recurse over the tree */
        if (!enter_nesting(parser)) {
            break;
        }
        spine++;
        op_token = consume(parser);
        trace_line(parser, "operator '%s' (level %d, %s): its right operand needs level >= %d",
                   ast_operator_text(info->op), info->level,
                   info->non_associative ? "non-associative" : "left-associative", info->level + 1);
        binary = ast_new(NODE_BINARY, op_token.line, op_token.column);
        binary->as.binary.op = info->op;
        binary->as.binary.left = left;
        token_free(&op_token);
        binary->as.binary.right = parse_binary(parser, info->level + 1);
        trace_line(parser, "build Binary '%s'", ast_operator_text(info->op));
        left = binary;
        chained_level = info->non_associative ? info->level : 0;
        chained_text = ast_operator_text(info->op);
    }
    parser->nesting -= spine;
    trace_leave(parser);
    return left;
}

/* <expr> ::= <or_expr>   (parsed by precedence climbing from the lowest level) */
static Node *parse_expr(Parser *parser)
{
    Node *node;
    if (!enter_nesting(parser)) {
        return ast_new(NODE_ERROR, parser->current.line, parser->current.column);
    }
    trace_enter(parser, "<expr> ::= <or_expr>   (precedence climbing)");
    node = parse_binary(parser, LOWEST_LEVEL);
    trace_leave(parser);
    leave_nesting(parser);
    return node;
}

/* <expr_list> ::= <expr> <expr_tail>
 * <expr_tail> ::= "," <expr> <expr_tail> | ε */
static void parse_expr_list(Parser *parser, NodeList *list)
{
    trace_enter(parser, "<expr_list> ::= <expr> <expr_tail>");
    ast_list_push(list, parse_expr(parser));
    while (check(parser, TOK_COMMA)) {
        trace_rule(parser, "<expr_tail> ::= \",\" <expr> <expr_tail>");
        skip_token(parser);
        ast_list_push(list, parse_expr(parser));
    }
    trace_rule(parser, "<expr_tail> ::= ε");
    trace_leave(parser);
}

/* ---- declarations --------------------------------------------------------------- */

/* <declarator>  ::= IDENT <decl_suffix>
 * <decl_suffix> ::= "=" <expr> | "[" INT_LIT "]" <array_init> | ε
 * <array_init>  ::= "=" "{" <expr_list> "}" | ε */
static Node *parse_declarator(Parser *parser)
{
    Node *declarator = ast_new(NODE_DECLARATOR, parser->current.line, parser->current.column);
    trace_enter(parser, "<declarator> ::= IDENT <decl_suffix>");
    declarator->as.declarator.name = expect_name(parser);
    if (check(parser, TOK_ASSIGN)) {
        trace_enter(parser, "<decl_suffix> ::= \"=\" <expr>");
        skip_token(parser);
        declarator->as.declarator.init = parse_expr(parser);
        trace_leave(parser);
    } else if (check(parser, TOK_LBRACKET)) {
        trace_enter(parser, "<decl_suffix> ::= \"[\" INT_LIT \"]\" <array_init>");
        skip_token(parser);
        declarator->as.declarator.is_array = 1;
        if (check(parser, TOK_INT_LIT)) {
            Token size = consume(parser);
            declarator->as.declarator.array_size = size.value.int_value;
            token_free(&size);
        } else {
            expect(parser, TOK_INT_LIT);
        }
        expect(parser, TOK_RBRACKET);
        if (check(parser, TOK_ASSIGN)) {
            trace_enter(parser, "<array_init> ::= \"=\" \"{\" <expr_list> \"}\"");
            skip_token(parser);
            declarator->as.declarator.has_init_list = 1;
            if (expect(parser, TOK_LBRACE)) {
                parser->in_init_list = 1;
                parse_expr_list(parser, &declarator->as.declarator.init_list);
            }
            expect(parser, TOK_RBRACE);
            if (!parser->panicking) {
                parser->in_init_list = 0; /* after an error, synchronize_statement clears it */
            }
            trace_leave(parser);
        } else {
            trace_rule(parser, "<array_init> ::= ε");
        }
        trace_leave(parser);
    } else {
        trace_rule(parser, "<decl_suffix> ::= ε");
    }
    trace_leave(parser);
    return declarator;
}

/* <var_decl>        ::= "bolted" <type> <declarator_list> ";" | <type> <declarator_list> ";"
 * <declarator_list> ::= <declarator> <decl_tail>
 * <decl_tail>       ::= "," <declarator> <decl_tail> | ε */
static Node *parse_var_decl(Parser *parser)
{
    Node *decl = ast_new(NODE_VAR_DECL, parser->current.line, parser->current.column);
    if (check(parser, TOK_KW_BOLTED)) {
        trace_enter(parser, "<var_decl> ::= \"bolted\" <type> <declarator_list> \";\"");
        skip_token(parser);
        decl->as.var_decl.is_bolted = 1;
    } else {
        trace_enter(parser, "<var_decl> ::= <type> <declarator_list> \";\"");
    }
    decl->as.var_decl.type = parse_type(parser);
    trace_enter(parser, "<declarator_list> ::= <declarator> <decl_tail>");
    ast_list_push(&decl->as.var_decl.declarators, parse_declarator(parser));
    while (check(parser, TOK_COMMA)) {
        trace_rule(parser, "<decl_tail> ::= \",\" <declarator> <decl_tail>");
        skip_token(parser);
        ast_list_push(&decl->as.var_decl.declarators, parse_declarator(parser));
    }
    trace_rule(parser, "<decl_tail> ::= ε");
    trace_leave(parser);
    expect(parser, TOK_SEMICOLON);
    trace_leave(parser);
    return decl;
}

/* <param>        ::= <type> IDENT <param_suffix>
 * <param_suffix> ::= "[" "]" | ε
 * The node's position is that of the name. */
static Node *parse_param(Parser *parser)
{
    Node *param = ast_new(NODE_PARAM, parser->current.line, parser->current.column);
    trace_enter(parser, "<param> ::= <type> IDENT <param_suffix>");
    param->as.param.type = parse_type(parser);
    param->line = parser->current.line;
    param->column = parser->current.column;
    param->as.param.name = expect_name(parser);
    if (check(parser, TOK_LBRACKET)) {
        trace_rule(parser, "<param_suffix> ::= \"[\" \"]\"");
        skip_token(parser);
        expect(parser, TOK_RBRACKET);
        param->as.param.is_array = 1;
    } else {
        trace_rule(parser, "<param_suffix> ::= ε");
    }
    trace_leave(parser);
    return param;
}

/* <params>     ::= <param> <param_tail> | ε
 * <param_tail> ::= "," <param> <param_tail> | ε */
static void parse_params(Parser *parser, NodeList *params)
{
    if (!check_type(parser)) {
        trace_rule(parser, "<params> ::= ε");
        return;
    }
    trace_enter(parser, "<params> ::= <param> <param_tail>");
    ast_list_push(params, parse_param(parser));
    while (check(parser, TOK_COMMA)) {
        trace_rule(parser, "<param_tail> ::= \",\" <param> <param_tail>");
        skip_token(parser);
        ast_list_push(params, parse_param(parser));
    }
    trace_rule(parser, "<param_tail> ::= ε");
    trace_leave(parser);
}

/* ---- statements ---------------------------------------------------------------- */

/* <index_opt> ::= "[" <expr> "]" | ε  — builds the assignment or refuel
 * target from the name already read: NODE_INDEX or NODE_VAR_REF. */
static Node *parse_index_opt(Parser *parser, char *name, int line, int column)
{
    Node *target;
    if (check(parser, TOK_LBRACKET)) {
        trace_enter(parser, "<index_opt> ::= \"[\" <expr> \"]\"");
        skip_token(parser);
        target = ast_new(NODE_INDEX, line, column);
        target->as.index.name = name;
        target->as.index.index = parse_expr(parser);
        expect(parser, TOK_RBRACKET);
        trace_leave(parser);
        return target;
    }
    trace_rule(parser, "<index_opt> ::= ε");
    target = ast_new(NODE_VAR_REF, line, column);
    target->as.var_ref.name = name;
    return target;
}

/* <assign_op> ::= "=" | "+=" | "-=" | "*=" | "/=" | "%=" */
static int assign_operator_of(TokenType type, Operator *op)
{
    switch (type) {
    case TOK_ASSIGN: *op = OP_ASSIGN; return 1;
    case TOK_PLUS_ASSIGN: *op = OP_ADD_ASSIGN; return 1;
    case TOK_MINUS_ASSIGN: *op = OP_SUB_ASSIGN; return 1;
    case TOK_STAR_ASSIGN: *op = OP_MUL_ASSIGN; return 1;
    case TOK_SLASH_ASSIGN: *op = OP_DIV_ASSIGN; return 1;
    case TOK_PERCENT_ASSIGN: *op = OP_MOD_ASSIGN; return 1;
    default: return 0;
    }
}

/* The part of an assignment after the name: <index_opt> <assign_op> <expr>.
 * The Assign node's position is the assignment operator. `expected` is
 * the text used if no assignment operator follows. */
static Node *parse_assignment_rest(Parser *parser, char *name, int line, int column,
                                   const char *expected)
{
    Node *assign = ast_new(NODE_ASSIGN, line, column);
    Operator op = OP_ASSIGN;
    assign->as.assign.target = parse_index_opt(parser, name, line, column);
    if (!parser->panicking && assign_operator_of(parser->current.type, &op)) {
        assign->line = parser->current.line;
        assign->column = parser->current.column;
        trace_rule(parser, "<assign_op> ::= \"%s\"", ast_operator_text(op));
        skip_token(parser);
    } else {
        error_unexpected(parser, expected);
    }
    assign->as.assign.op = op;
    assign->as.assign.value = parse_expr(parser);
    return assign;
}

/* <assign_stmt> ::= IDENT <index_opt> <assign_op> <expr>   (no ';': used in laps) */
static Node *parse_assign_stmt(Parser *parser)
{
    Node *assign;
    int line = parser->current.line;
    int column = parser->current.column;
    char *name;
    trace_enter(parser, "<assign_stmt> ::= IDENT <index_opt> <assign_op> <expr>");
    name = expect_name(parser);
    assign = parse_assignment_rest(parser, name, line, column, "an assignment operator");
    trace_leave(parser);
    return assign;
}

/* <ident_stmt> ::= IDENT <ident_tail> ";"
 * <ident_tail> ::= "(" <args> ")" | <index_opt> <assign_op> <expr>
 * (the left-factored form of call statement / assignment statement) */
static Node *parse_ident_stmt(Parser *parser)
{
    Node *stmt;
    int line = parser->current.line;
    int column = parser->current.column;
    char *name;
    trace_enter(parser, "<ident_stmt> ::= IDENT <ident_tail> \";\"");
    name = expect_name(parser);
    if (check(parser, TOK_LPAREN)) {
        trace_enter(parser, "<ident_tail> ::= \"(\" <args> \")\"");
        stmt = ast_new(NODE_CALL_STMT, line, column);
        stmt->as.call_stmt.call = parse_call_rest(parser, name, line, column);
        trace_leave(parser);
    } else {
        trace_enter(parser, "<ident_tail> ::= <index_opt> <assign_op> <expr>");
        stmt = parse_assignment_rest(parser, name, line, column, "'(' or an assignment operator");
        trace_leave(parser);
    }
    expect(parser, TOK_SEMICOLON);
    trace_leave(parser);
    return stmt;
}

/* "(" <expr> ")" — the condition of steer, gearbox, cruise. */
static Node *parse_condition(Parser *parser)
{
    Node *condition;
    expect(parser, TOK_LPAREN);
    condition = parse_expr(parser);
    expect(parser, TOK_RPAREN);
    return condition;
}

/* <if_stmt>   ::= "steer" "(" <expr> ")" <block> <else_part>
 * <else_part> ::= "detour" <else_tail> | ε
 * <else_tail> ::= <block> | <if_stmt>
 * A 'detour' can only follow the '}' of its own steer block, so there is no
 * dangling else (LANGUAGE_SPEC.md §7.2). */
static Node *parse_if(Parser *parser)
{
    Node *node = ast_new(NODE_IF, parser->current.line, parser->current.column);
    if (!enter_nesting(parser)) {
        return node;
    }
    trace_enter(parser, "<if_stmt> ::= \"steer\" \"(\" <expr> \")\" <block> <else_part>");
    expect(parser, TOK_KW_STEER);
    node->as.if_stmt.condition = parse_condition(parser);
    node->as.if_stmt.then_block = parse_block(parser);
    if (check(parser, TOK_KW_DETOUR)) {
        trace_enter(parser, "<else_part> ::= \"detour\" <else_tail>");
        skip_token(parser);
        if (check(parser, TOK_KW_STEER)) {
            trace_enter(parser, "<else_tail> ::= <if_stmt>");
            node->as.if_stmt.else_branch = parse_if(parser);
            trace_leave(parser);
        } else if (check(parser, TOK_LBRACE)) {
            trace_enter(parser, "<else_tail> ::= <block>");
            node->as.if_stmt.else_branch = parse_block(parser);
            trace_leave(parser);
        } else {
            error_unexpected(parser, "'{' or 'steer' after 'detour'");
        }
        trace_leave(parser);
    } else {
        trace_rule(parser, "<else_part> ::= ε");
    }
    trace_leave(parser);
    leave_nesting(parser);
    return node;
}

/* The statements of a gear/idle clause: "<stmt> <stmt_list>", i.e. one or
 * more statements, ending at the next 'gear', 'idle' or '}'. */
static void parse_clause_body(Parser *parser, Node *clause)
{
    if (parser->panicking) {
        return;
    }
    if (!starts_statement(parser->current.type)) {
        error_unexpected(parser, "a statement (every clause needs at least one)");
        return;
    }
    parse_stmt_list(parser, &clause->as.gear_clause.statements);
}

/* <label> ::= INT_LIT | "-" INT_LIT | CHAR_LIT */
static void parse_label(Parser *parser, Node *clause)
{
    if (check(parser, TOK_INT_LIT)) {
        Token token = consume(parser);
        trace_rule(parser, "<label> ::= INT_LIT");
        clause->as.gear_clause.label_value = token.value.int_value;
        token_free(&token);
    } else if (check(parser, TOK_MINUS)) {
        trace_rule(parser, "<label> ::= \"-\" INT_LIT");
        skip_token(parser);
        if (check(parser, TOK_INT_LIT)) {
            Token token = consume(parser);
            clause->as.gear_clause.label_value = -token.value.int_value;
            token_free(&token);
        } else {
            expect(parser, TOK_INT_LIT);
        }
    } else if (check(parser, TOK_CHAR_LIT)) {
        Token token = consume(parser);
        trace_rule(parser, "<label> ::= CHAR_LIT");
        clause->as.gear_clause.label_is_char = 1;
        clause->as.gear_clause.label_value = token.value.char_value;
        token_free(&token);
    } else {
        error_unexpected(parser, "a gear label (an integer or character literal)");
    }
}

/* <gear_clause> ::= "gear" <label> ":" <stmt> <stmt_list> */
static Node *parse_gear_clause(Parser *parser)
{
    Node *clause = ast_new(NODE_GEAR_CLAUSE, parser->current.line, parser->current.column);
    trace_enter(parser, "<gear_clause> ::= \"gear\" <label> \":\" <stmt> <stmt_list>");
    expect(parser, TOK_KW_GEAR);
    parse_label(parser, clause);
    expect(parser, TOK_COLON);
    parse_clause_body(parser, clause);
    trace_leave(parser);
    return clause;
}

/* <idle_opt> ::= "idle" ":" <stmt> <stmt_list> | ε   (the idle part) */
static Node *parse_idle_clause(Parser *parser)
{
    Node *clause = ast_new(NODE_GEAR_CLAUSE, parser->current.line, parser->current.column);
    clause->as.gear_clause.is_default = 1;
    trace_enter(parser, "<idle_opt> ::= \"idle\" \":\" <stmt> <stmt_list>");
    expect(parser, TOK_KW_IDLE);
    expect(parser, TOK_COLON);
    parse_clause_body(parser, clause);
    trace_leave(parser);
    return clause;
}

/* <switch_stmt> ::= "gearbox" "(" <expr> ")" "{" <gear_list> <idle_opt> "}"
 * <gear_list>   ::= <gear_clause> <gear_list> | ε
 * Error handling: a clause whose head is broken is skipped up to the next
 * clause; a 'gear' after 'idle:', or a second 'idle:', is reported and then
 * parsed anyway, so the rest of the gearbox is still checked. */
static Node *parse_gearbox(Parser *parser)
{
    Node *node = ast_new(NODE_GEARBOX, parser->current.line, parser->current.column);
    /* a clause body holds statements without braces, so a gearbox counts
     * as one nesting level itself (nested gearboxes cannot overflow the stack) */
    if (!enter_nesting(parser)) {
        return node;
    }
    trace_enter(parser, "<switch_stmt> ::= \"gearbox\" \"(\" <expr> \")\" \"{\" <gear_list> <idle_opt> \"}\"");
    expect(parser, TOK_KW_GEARBOX);
    node->as.gearbox.subject = parse_condition(parser);
    if (expect(parser, TOK_LBRACE)) {
        for (;;) {
            TokenType type = parser->current.type;
            if (parser->panicking || type == TOK_RBRACE || type == TOK_EOF || type == TOK_KW_ENGINE) {
                break;
            }
            if (type != TOK_KW_GEAR && type != TOK_KW_IDLE) {
                /* a statement (or anything else) outside any clause */
                error_unexpected(parser, "'gear', 'idle' or '}'");
                synchronize_clause(parser);
                continue;
            }
            if (type == TOK_KW_GEAR) {
                if (node->as.gearbox.default_clause != NULL) {
                    syntax_error_at(parser, parser->current.line, parser->current.column,
                                    "'idle:' must be the last clause of a gearbox");
                }
                trace_enter(parser, "<gear_list> ::= <gear_clause> <gear_list>");
                ast_list_push(&node->as.gearbox.clauses, parse_gear_clause(parser));
                trace_leave(parser);
            } else if (node->as.gearbox.default_clause != NULL) {
                syntax_error_at(parser, parser->current.line, parser->current.column,
                                "a gearbox can have only one 'idle:' clause");
                ast_free(parse_idle_clause(parser));
            } else {
                trace_rule(parser, "<gear_list> ::= ε");
                node->as.gearbox.default_clause = parse_idle_clause(parser);
            }
            if (parser->panicking) {
                synchronize_clause(parser);
            }
        }
        if (node->as.gearbox.default_clause == NULL) {
            trace_rule(parser, "<gear_list> ::= ε");
            trace_rule(parser, "<idle_opt> ::= ε");
        }
        expect(parser, TOK_RBRACE);
    }
    trace_leave(parser);
    leave_nesting(parser);
    return node;
}

/* <for_init> ::= <type> IDENT <init_opt> | <assign_stmt>
 * <init_opt> ::= "=" <expr> | ε
 * A declaration becomes a VAR_DECL with one declarator. */
static Node *parse_for_init(Parser *parser)
{
    if (check_type(parser)) {
        Node *decl = ast_new(NODE_VAR_DECL, parser->current.line, parser->current.column);
        Node *declarator;
        trace_enter(parser, "<for_init> ::= <type> IDENT <init_opt>");
        decl->as.var_decl.type = parse_type(parser);
        declarator = ast_new(NODE_DECLARATOR, parser->current.line, parser->current.column);
        declarator->as.declarator.name = expect_name(parser);
        if (check(parser, TOK_ASSIGN)) {
            trace_enter(parser, "<init_opt> ::= \"=\" <expr>");
            skip_token(parser);
            declarator->as.declarator.init = parse_expr(parser);
            trace_leave(parser);
        } else {
            trace_rule(parser, "<init_opt> ::= ε");
        }
        ast_list_push(&decl->as.var_decl.declarators, declarator);
        trace_leave(parser);
        return decl;
    }
    if (check(parser, TOK_IDENT)) {
        Node *assign;
        trace_enter(parser, "<for_init> ::= <assign_stmt>");
        assign = parse_assign_stmt(parser);
        trace_leave(parser);
        return assign;
    }
    error_unexpected(parser, "a declaration or an assignment");
    return NULL;
}

/* <for_stmt> ::= "laps" "(" <for_init> ";" <expr> ";" <assign_stmt> ")" <block> */
static Node *parse_for(Parser *parser)
{
    Node *node = ast_new(NODE_FOR, parser->current.line, parser->current.column);
    trace_enter(parser, "<for_stmt> ::= \"laps\" \"(\" <for_init> \";\" <expr> \";\" <assign_stmt> \")\" <block>");
    expect(parser, TOK_KW_LAPS);
    if (expect(parser, TOK_LPAREN)) {
        parser->in_for_header = 1;
    }
    node->as.for_stmt.init = parse_for_init(parser);
    expect(parser, TOK_SEMICOLON);
    node->as.for_stmt.condition = parse_expr(parser);
    expect(parser, TOK_SEMICOLON);
    if (check(parser, TOK_IDENT)) {
        node->as.for_stmt.step = parse_assign_stmt(parser);
    } else {
        error_unexpected(parser, "an assignment (the loop step)");
    }
    expect(parser, TOK_RPAREN);
    if (!parser->panicking) {
        parser->in_for_header = 0; /* after an error, synchronize_statement clears it */
    }
    node->as.for_stmt.body = parse_block(parser);
    trace_leave(parser);
    return node;
}

/* <while_stmt> ::= "cruise" "(" <expr> ")" <block> */
static Node *parse_while(Parser *parser)
{
    Node *node = ast_new(NODE_WHILE, parser->current.line, parser->current.column);
    trace_enter(parser, "<while_stmt> ::= \"cruise\" \"(\" <expr> \")\" <block>");
    expect(parser, TOK_KW_CRUISE);
    node->as.loop.condition = parse_condition(parser);
    node->as.loop.body = parse_block(parser);
    trace_leave(parser);
    return node;
}

/* <do_while_stmt> ::= "rev" <block> "cruise" "(" <expr> ")" ";" */
static Node *parse_do_while(Parser *parser)
{
    Node *node = ast_new(NODE_DO_WHILE, parser->current.line, parser->current.column);
    trace_enter(parser, "<do_while_stmt> ::= \"rev\" <block> \"cruise\" \"(\" <expr> \")\" \";\"");
    expect(parser, TOK_KW_REV);
    if (!parser->panicking && parser->current.type != TOK_LBRACE
        && starts_statement(parser->current.type) && parser->current.type != TOK_KW_CRUISE) {
        /* phrase-level recovery: "rev stmt cruise (c);" without braces. The
         * error is reported and the one statement is taken as the body, so
         * the "cruise (c);" that follows is not parsed as a new while loop. */
        Node *body = ast_new(NODE_BLOCK, parser->current.line, parser->current.column);
        Node *stmt;
        syntax_error_at(parser, parser->current.line, parser->current.column,
                        "expected '{' after 'rev' (a loop body needs braces)");
        /* counts as one nesting level, like the block it replaces, so
         * "rev rev rev ..." cannot overflow the stack */
        stmt = NULL;
        if (enter_nesting(parser)) {
            stmt = parse_stmt(parser);
            leave_nesting(parser);
        }
        if (stmt != NULL) {
            ast_list_push(&body->as.block.statements, stmt);
        }
        node->as.loop.body = body;
    } else {
        node->as.loop.body = parse_block(parser);
    }
    expect(parser, TOK_KW_CRUISE);
    node->as.loop.condition = parse_condition(parser);
    expect(parser, TOK_SEMICOLON);
    trace_leave(parser);
    return node;
}

/* <break_stmt> ::= "brake" ";"   and   <continue_stmt> ::= "bypass" ";" */
static Node *parse_jump(Parser *parser, NodeKind kind)
{
    Node *node = ast_new(kind, parser->current.line, parser->current.column);
    trace_rule(parser, kind == NODE_BREAK ? "<break_stmt> ::= \"brake\" \";\"" : "<continue_stmt> ::= \"bypass\" \";\"");
    skip_token(parser);
    expect(parser, TOK_SEMICOLON);
    return node;
}

/* <return_stmt>  ::= "exhaust" <return_value> ";"
 * <return_value> ::= <expr> | ε   (chosen by FIRST(<expr>)) */
static Node *parse_return(Parser *parser)
{
    Node *node = ast_new(NODE_RETURN, parser->current.line, parser->current.column);
    trace_enter(parser, "<return_stmt> ::= \"exhaust\" <return_value> \";\"");
    expect(parser, TOK_KW_EXHAUST);
    if (!parser->panicking && starts_expression(parser->current.type)) {
        trace_enter(parser, "<return_value> ::= <expr>");
        node->as.return_stmt.value = parse_expr(parser);
        trace_leave(parser);
    } else {
        trace_rule(parser, "<return_value> ::= ε");
    }
    expect(parser, TOK_SEMICOLON);
    trace_leave(parser);
    return node;
}

/* <output_stmt> ::= "honk" "(" <expr_list> ")" ";" */
static Node *parse_honk(Parser *parser)
{
    Node *node = ast_new(NODE_HONK, parser->current.line, parser->current.column);
    trace_enter(parser, "<output_stmt> ::= \"honk\" \"(\" <expr_list> \")\" \";\"");
    expect(parser, TOK_KW_HONK);
    expect(parser, TOK_LPAREN);
    if (!parser->panicking) {
        parse_expr_list(parser, &node->as.honk.args);
    }
    expect(parser, TOK_RPAREN);
    expect(parser, TOK_SEMICOLON);
    trace_leave(parser);
    return node;
}

/* <input_stmt> ::= "refuel" "(" <lvalue> ")" ";"
 * <lvalue>     ::= IDENT <index_opt> */
static Node *parse_refuel(Parser *parser)
{
    Node *node = ast_new(NODE_REFUEL, parser->current.line, parser->current.column);
    trace_enter(parser, "<input_stmt> ::= \"refuel\" \"(\" <lvalue> \")\" \";\"");
    expect(parser, TOK_KW_REFUEL);
    expect(parser, TOK_LPAREN);
    if (check(parser, TOK_IDENT)) {
        int line = parser->current.line;
        int column = parser->current.column;
        char *name;
        trace_enter(parser, "<lvalue> ::= IDENT <index_opt>");
        name = expect_name(parser);
        node->as.refuel.target = parse_index_opt(parser, name, line, column);
        trace_leave(parser);
    } else {
        error_unexpected(parser, "a variable or array element");
    }
    expect(parser, TOK_RPAREN);
    expect(parser, TOK_SEMICOLON);
    trace_leave(parser);
    return node;
}

/* <stmt> ::= <var_decl> | <ident_stmt> | <if_stmt> | <switch_stmt> | <for_stmt>
 *          | <while_stmt> | <do_while_stmt> | <break_stmt> | <continue_stmt>
 *          | <return_stmt> | <output_stmt> | <input_stmt>
 * The first token alone selects the alternative (LL(1) predict sets). */
static Node *parse_stmt(Parser *parser)
{
    Node *stmt = NULL;
    switch (parser->current.type) {
    case TOK_KW_BOLTED: case TOK_KW_RPM: case TOK_KW_FUEL:
    case TOK_KW_CAR: case TOK_KW_CONVOY: case TOK_KW_IGNITION:
        trace_enter(parser, "<stmt> ::= <var_decl>");
        stmt = parse_var_decl(parser);
        break;
    case TOK_IDENT:
        trace_enter(parser, "<stmt> ::= <ident_stmt>");
        stmt = parse_ident_stmt(parser);
        break;
    case TOK_KW_STEER:
        trace_enter(parser, "<stmt> ::= <if_stmt>");
        stmt = parse_if(parser);
        break;
    case TOK_KW_GEARBOX:
        trace_enter(parser, "<stmt> ::= <switch_stmt>");
        stmt = parse_gearbox(parser);
        break;
    case TOK_KW_LAPS:
        trace_enter(parser, "<stmt> ::= <for_stmt>");
        stmt = parse_for(parser);
        break;
    case TOK_KW_CRUISE:
        trace_enter(parser, "<stmt> ::= <while_stmt>");
        stmt = parse_while(parser);
        break;
    case TOK_KW_REV:
        trace_enter(parser, "<stmt> ::= <do_while_stmt>");
        stmt = parse_do_while(parser);
        break;
    case TOK_KW_BRAKE:
        trace_enter(parser, "<stmt> ::= <break_stmt>");
        stmt = parse_jump(parser, NODE_BREAK);
        break;
    case TOK_KW_BYPASS:
        trace_enter(parser, "<stmt> ::= <continue_stmt>");
        stmt = parse_jump(parser, NODE_CONTINUE);
        break;
    case TOK_KW_EXHAUST:
        trace_enter(parser, "<stmt> ::= <return_stmt>");
        stmt = parse_return(parser);
        break;
    case TOK_KW_HONK:
        trace_enter(parser, "<stmt> ::= <output_stmt>");
        stmt = parse_honk(parser);
        break;
    case TOK_KW_REFUEL:
        trace_enter(parser, "<stmt> ::= <input_stmt>");
        stmt = parse_refuel(parser);
        break;
    default:
        error_unexpected(parser, "a statement");
        return NULL;
    }
    trace_leave(parser);
    return stmt;
}

/* <stmt_list> ::= <stmt> <stmt_list> | ε   (written as a loop)
 * The list ends at a token of FOLLOW(<stmt_list>). Any other token that
 * cannot start a statement is a syntax error. This is where panic-mode
 * recovery resumes: after a broken statement the list synchronizes and
 * goes on with the next statement. */
static void parse_stmt_list(Parser *parser, NodeList *list)
{
    if (parser->panicking) {
        return;
    }
    while (!ends_statement_list(parser->current.type)) {
        long consumed_before = parser->consumed;
        int parens_before = parser->open_parens;
        if (starts_statement(parser->current.type)) {
            Node *stmt;
            trace_enter(parser, "<stmt_list> ::= <stmt> <stmt_list>");
            stmt = parse_stmt(parser);
            trace_leave(parser);
            if (stmt != NULL) {
                ast_list_push(list, stmt);
            }
        } else {
            error_unexpected(parser, "a statement");
        }
        if (parser->panicking) {
            if (parser->consumed == consumed_before && parser->current.type != TOK_LBRACE) {
                /* the statement consumed nothing: force progress (a '{' is
                 * not skipped here, because synchronization skips its whole
                 * group, and that consumes it) */
                skip_token(parser);
            }
            synchronize_statement(parser, parens_before);
            if (parser->panicking) {
                return; /* stopped at 'engine' or end of file */
            }
        }
    }
    trace_rule(parser, "<stmt_list> ::= ε");
}

/* Error recovery for a 'gear'/'idle' clause head inside a block (outside
 * any gearbox): it ends <stmt_list> (it is in FOLLOW), so without this every
 * enclosing block would report "expected '}'" in turn. Reports it once,
 * skips the clause head ("gear" <label> ":" or "idle" ":") and lets the
 * block go on with the clause's statements. */
static void skip_misplaced_clause(Parser *parser)
{
    int skipped = 0;
    syntax_error_at(parser, parser->current.line, parser->current.column,
                    "'%s' clause outside a gearbox",
                    parser->current.type == TOK_KW_GEAR ? "gear" : "idle");
    if (parser->current.type == TOK_KW_GEAR) {
        skip_token(parser);
        /* the label: at most two tokens ("-" INT_LIT), and only label-like
         * tokens, so the next statement is not swallowed if ':' is missing */
        while (skipped < 2 && (parser->current.type == TOK_MINUS || parser->current.type == TOK_INT_LIT
                               || parser->current.type == TOK_CHAR_LIT || parser->current.type == TOK_FLOAT_LIT)) {
            skip_token(parser);
            skipped++;
        }
    } else {
        skip_token(parser); /* 'idle' has no label */
    }
    if (parser->current.type == TOK_COLON) {
        skip_token(parser);
        skipped++;
    }
    trace_recovery(parser, skipped + 1);
}

/* <block> ::= "{" <stmt_list> "}" */
static Node *parse_block(Parser *parser)
{
    Node *block = ast_new(NODE_BLOCK, parser->current.line, parser->current.column);
    if (!enter_nesting(parser)) {
        return block;
    }
    trace_enter(parser, "<block> ::= \"{\" <stmt_list> \"}\"");
    if (expect(parser, TOK_LBRACE)) {
        parse_stmt_list(parser, &block->as.block.statements);
        while (!parser->panicking
               && (parser->current.type == TOK_KW_GEAR || parser->current.type == TOK_KW_IDLE)) {
            skip_misplaced_clause(parser);
            parse_stmt_list(parser, &block->as.block.statements);
        }
        expect(parser, TOK_RBRACE);
    }
    trace_leave(parser);
    leave_nesting(parser);
    return block;
}

/* ---- program ------------------------------------------------------------------ */

/* <func_def> ::= "engine" <ret_type> <func_name> "(" <params> ")" <block>
 * The node's position is that of the function name. */
static Node *parse_func_def(Parser *parser)
{
    Node *func = ast_new(NODE_FUNC_DEF, parser->current.line, parser->current.column);
    trace_enter(parser, "<func_def> ::= \"engine\" <ret_type> <func_name> \"(\" <params> \")\" <block>");
    expect(parser, TOK_KW_ENGINE);
    func->as.func_def.return_type = parse_ret_type(parser);
    func->line = parser->current.line;
    func->column = parser->current.column;
    func->as.func_def.name = parse_func_name(parser);
    expect(parser, TOK_LPAREN);
    if (!parser->panicking) {
        parse_params(parser, &func->as.func_def.params);
    }
    expect(parser, TOK_RPAREN);
    if (!parser->panicking) {
        func->as.func_def.body = parse_block(parser);
    }
    trace_leave(parser);
    return func;
}

/* <top_item> ::= <func_def> | <var_decl> */
static Node *parse_top_item(Parser *parser)
{
    Node *item = NULL;
    if (parser->current.type == TOK_KW_ENGINE) {
        trace_enter(parser, "<top_item> ::= <func_def>");
        item = parse_func_def(parser);
        trace_leave(parser);
    } else if (parser->current.type == TOK_KW_BOLTED || is_type_token(parser->current.type)) {
        trace_enter(parser, "<top_item> ::= <var_decl>");
        item = parse_var_decl(parser);
        trace_leave(parser);
    } else {
        error_unexpected(parser, "a function definition ('engine') or a global declaration");
    }
    return item;
}

/* <program>  ::= <top_list>
 * <top_list> ::= <top_item> <top_list> | ε   (written as a loop) */
Node *parse_program(Lexer *lexer, FILE *trace)
{
    Parser parser;
    Node *program;

    memset(&parser, 0, sizeof parser);
    parser.lexer = lexer;
    parser.trace = trace;
    parser.current = lexer_next(lexer);
    program = ast_new(NODE_PROGRAM, 1, 1);

    trace_enter(&parser, "<program> ::= <top_list>");
    while (parser.current.type != TOK_EOF) {
        Node *item;
        long consumed_before = parser.consumed;
        trace_enter(&parser, "<top_list> ::= <top_item> <top_list>");
        item = parse_top_item(&parser);
        trace_leave(&parser);
        if (item != NULL) {
            ast_list_push(&program->as.program.items, item);
        }
        if (parser.panicking) {
            if (parser.consumed == consumed_before) {
                skip_token(&parser); /* force progress */
            }
            synchronize_top_level(&parser);
        }
    }
    trace_rule(&parser, "<top_list> ::= ε");
    trace_leave(&parser);
    if (trace != NULL) {
        fprintf(trace, "%s\n", diag_error_count() == 0 ? "accept" : "syntax analysis finished with errors");
    }
    token_free(&parser.current);
    return program;
}
