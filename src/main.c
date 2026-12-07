/*
 * main.c — command-line driver for trqc, the TORQUE compiler.
 *
 * It parses the command line described in the CLI contract (CLAUDE.md),
 * checks that the source file can be opened, and runs the compiler up to
 * the phase whose output was asked for (or the whole pipeline and the VM).
 * --passes=LIST selects the Phase 6 optimization passes; --all-phases shows
 * the output of all seven phases of one program in a single run.
 *
 * Exit codes (diag.h, LANGUAGE_SPEC.md §10): 0 success, 1 compile errors,
 * 2 usage or file error, 3 runtime error.
 */
#include "ast.h"
#include "cfg.h"
#include "codegen.h"
#include "dag.h"
#include "diag.h"
#include "lexer.h"
#include "optimizer.h"
#include "parser.h"
#include "semantic.h"
#include "symtab.h"
#include "tac.h"
#include "vm.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

/* Runs the compiler for one output mode; returns the exit code. */
typedef int (*ModeRunner)(const char *source_path);

/* One entry per CLI flag: what it shows and which project phase builds it. */
typedef struct {
    const char *flag;        /* e.g. "--tokens"; NULL marks the default mode */
    const char *description; /* one line for the usage text */
    int phase;               /* project phase that implements this output */
    ModeRunner run;          /* the code that produces this output */
} ModeInfo;

static int run_tokens(const char *source_path);
static int run_parse_trace(const char *source_path);
static int run_ast(const char *source_path);
static int run_dag(const char *source_path);
static int run_symbols(const char *source_path);
static int run_tac(const char *source_path);
static int run_cfg(const char *source_path);
static int run_opt_tac(const char *source_path);
static int run_opt_report(const char *source_path);
static int run_asm(const char *source_path);
static int run_vm(const char *source_path);
static int run_all_phases(const char *source_path);

static const ModeInfo MODES[] = {
    { "--tokens",      "token stream (type, lexeme, line:col)",         2, run_tokens },
    { "--parse-trace", "parser trace / derivation steps",               3, run_parse_trace },
    { "--ast",         "abstract syntax tree",                          3, run_ast },
    { "--dag",         "DAG of expressions / basic blocks",             4, run_dag },
    { "--symbols",     "symbol table with scopes and types",            4, run_symbols },
    { "--tac",         "unoptimized three-address code",                5, run_tac },
    { "--cfg",         "basic blocks and control-flow graph",           6, run_cfg },
    { "--opt-tac",     "optimized three-address code",                  6, run_opt_tac },
    { "--opt-report",  "original vs optimized TAC, per-technique log",  6, run_opt_report },
    { "--asm",         "VM instructions, register allocation, cost",    7, run_asm },
    { "--run",         "compile and execute on the TORQUE VM",          7, run_vm },
    { "--all-phases",  "show all 7 phases of the program, in order",    7, run_all_phases },
    { NULL,            "(no flag) full pipeline, then run",             7, run_vm },
};

/* The optimization passes to run (Phase 6): all of them unless the command
 * line has --passes=LIST (to switch each technique on or off, and to compare
 * optimized with unoptimized programs). */
static OptOptions pass_options;

/* Prints a one-line summary after a phase that reported errors. */
static int stop_after_errors(const char *phase_name)
{
    int count = diag_error_count();
    fflush(stdout);
    fprintf(stderr, "trqc: %d error%s; stopped after %s\n", count, count == 1 ? "" : "s", phase_name);
    return EXIT_COMPILE_ERROR;
}

/* --tokens (Phase 2): prints every token of the file, one per line, then
 * exits with 1 if the lexer reported any error. */
static int run_tokens(const char *source_path)
{
    Lexer *lexer = lexer_create(source_path);
    if (lexer == NULL) {
        fprintf(stderr, "trqc: error: cannot open '%s': %s\n", source_path, strerror(errno));
        return EXIT_USAGE_ERROR;
    }
    for (;;) {
        Token token = lexer_next(lexer);
        int at_end = (token.type == TOK_EOF);
        token_print(&token, stdout);
        token_free(&token);
        if (at_end) {
            break;
        }
    }
    lexer_destroy(lexer);
    if (diag_error_count() > 0) {
        return stop_after_errors("lexical analysis");
    }
    return EXIT_OK;
}

/* Runs the lexer and the parser over the file (the parser pulls tokens from
 * the lexer on demand, so both run in one pass). trace: where to write the
 * parse trace, or NULL. On success returns EXIT_OK and stores the AST in
 * *root (the caller frees it); after any error returns 1 and *root is NULL. */
static int parse_source(const char *source_path, FILE *trace, Node **root)
{
    Lexer *lexer = lexer_create(source_path);
    *root = NULL;
    if (lexer == NULL) {
        fprintf(stderr, "trqc: error: cannot open '%s': %s\n", source_path, strerror(errno));
        return EXIT_USAGE_ERROR;
    }
    *root = parse_program(lexer, trace);
    lexer_destroy(lexer);
    if (diag_error_count() > 0) {
        ast_free(*root);
        *root = NULL;
        return stop_after_errors("syntax analysis");
    }
    return EXIT_OK;
}

/* --parse-trace (Phase 3): prints every production the recursive-descent
 * parser chooses and every token it matches. */
static int run_parse_trace(const char *source_path)
{
    Node *root;
    int code = parse_source(source_path, stdout, &root);
    ast_free(root);
    return code;
}

/* Front end up to Phase 4: lexing + parsing, then semantic analysis.
 * On success returns EXIT_OK with the annotated AST in *root and the symbol
 * table in *table (the caller frees both); otherwise both are NULL. */
static int analyze_source(const char *source_path, Node **root, SymbolTable **table)
{
    int code = parse_source(source_path, NULL, root);
    *table = NULL;
    if (code != EXIT_OK) {
        return code;
    }
    *table = semantic_analyze(*root);
    if (diag_error_count() > 0) {
        ast_free(*root);
        symtab_destroy(*table);
        *root = NULL;
        *table = NULL;
        return stop_after_errors("semantic analysis");
    }
    return EXIT_OK;
}

/* --ast (Phase 3, annotated since Phase 4): prints the syntax tree with the
 * type, constant value and symbol of every node. */
static int run_ast(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    int code = analyze_source(source_path, &root, &table);
    if (code == EXIT_OK) {
        ast_print(root, stdout);
        ast_free(root);
        symtab_destroy(table);
    }
    return code;
}

/* --symbols (Phase 4): prints every scope and its symbols. */
static int run_symbols(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    int code = analyze_source(source_path, &root, &table);
    if (code == EXIT_OK) {
        symtab_print(table, stdout);
        ast_free(root);
        symtab_destroy(table);
    }
    return code;
}

/* --dag (Phases 4 and 6): prints the DAG of the expressions of every
 * statement, then the DAG of every basic block of the TAC. */
static int run_dag(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    int code = analyze_source(source_path, &root, &table);
    if (code == EXIT_OK) {
        TacProgram *tac = tac_generate(root, table);
        dag_print_program(root, stdout);
        dag_print_blocks(tac, stdout);
        tac_free(tac);
        ast_free(root);
        symtab_destroy(table);
    }
    return code;
}

/* --tac (Phase 5): prints the unoptimized three-address code. */
static int run_tac(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    int code = analyze_source(source_path, &root, &table);
    if (code == EXIT_OK) {
        TacProgram *tac = tac_generate(root, table);
        tac_print(tac, stdout);
        tac_free(tac);
        ast_free(root);
        symtab_destroy(table);
    }
    return code;
}

/* --cfg (Phase 6): the basic blocks and control-flow graph of every
 * function of the unoptimized TAC. */
static int run_cfg(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    int code = analyze_source(source_path, &root, &table);
    if (code == EXIT_OK) {
        TacProgram *tac = tac_generate(root, table);
        for (int index = 0; index < tac->function_count; index++) {
            Cfg *cfg = cfg_build(&tac->functions[index]);
            if (index > 0) {
                printf("\n");
            }
            cfg_print(tac, cfg, stdout);
            cfg_free(cfg);
        }
        tac_free(tac);
        ast_free(root);
        symtab_destroy(table);
    }
    return code;
}

/* --opt-tac (Phase 6): the TAC after the selected optimization passes. */
static int run_opt_tac(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    int code = analyze_source(source_path, &root, &table);
    if (code == EXIT_OK) {
        TacProgram *tac = tac_generate(root, table);
        optimize_program(tac, &pass_options, NULL);
        tac_print(tac, stdout);
        tac_free(tac);
        ast_free(root);
        symtab_destroy(table);
    }
    return code;
}

/* --opt-report (Phase 6): original and optimized TAC side by side, every
 * change each technique made, and a per-technique summary table. */
static int run_opt_report(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    int code = analyze_source(source_path, &root, &table);
    if (code == EXIT_OK) {
        TacProgram *original = tac_generate(root, table);
        TacProgram *optimized = tac_generate(root, table);
        OptLog log;
        memset(&log, 0, sizeof log);
        optimize_program(optimized, &pass_options, &log);
        opt_print_report(original, optimized, &pass_options, &log, stdout);
        opt_log_free(&log);
        tac_free(original);
        tac_free(optimized);
        ast_free(root);
        symtab_destroy(table);
    }
    return code;
}

/* --asm (Phase 7): the VM code generated from the optimized TAC, with the
 * register allocation, instruction costs and the peephole log. */
static int run_asm(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    int code = analyze_source(source_path, &root, &table);
    if (code == EXIT_OK) {
        TacProgram *tac = tac_generate(root, table);
        CodegenReport report;
        VmProgram *program;
        optimize_program(tac, &pass_options, NULL);
        program = codegen_generate(tac, &report);
        codegen_print(program, tac, &report, stdout);
        codegen_report_free(&report);
        vm_program_free(program);
        tac_free(tac);
        ast_free(root);
        symtab_destroy(table);
    }
    return code;
}

/* --run and the default mode (Phase 7): the whole pipeline, then the
 * program runs on the VM. Exit code 3 after a run-time error. */
static int run_vm(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    int code = analyze_source(source_path, &root, &table);
    if (code == EXIT_OK) {
        TacProgram *tac = tac_generate(root, table);
        VmProgram *program;
        optimize_program(tac, &pass_options, NULL);
        program = codegen_generate(tac, NULL);
        tac_free(tac);
        ast_free(root);
        symtab_destroy(table);
        code = vm_run(program);
        vm_program_free(program);
    }
    return code;
}

/* A heading that separates the phases in --all-phases. `alone` is the
 * option that shows this phase by itself ("" for none). */
static void phase_banner(int number, const char *title, const char *alone)
{
    printf("\n========================================================================\n");
    printf("PHASE %d: %s\n", number, title);
    if (alone[0] != '\0') {
        printf("(on its own: trqc <file> %s)\n", alone);
    }
    printf("========================================================================\n");
}

/* Phase 1 view: the source program with line numbers. Returns 0 if the file
 * cannot be read. */
static int print_source(const char *source_path)
{
    FILE *source = fopen(source_path, "rb");
    int line = 1;
    int at_line_start = 1;
    int character;
    if (source == NULL) {
        fprintf(stderr, "trqc: error: cannot open '%s': %s\n", source_path, strerror(errno));
        return 0;
    }
    while ((character = fgetc(source)) != EOF) {
        if (character == '\r') {
            continue;
        }
        if (at_line_start) {
            printf("%4d | ", line);
            at_line_start = 0;
        }
        if (character == '\n' || character == '\t' || (character >= 32 && character < 127)) {
            putchar(character);
        } else {
            printf("\\x%02X", (unsigned)character); /* a byte that is not printable text */
        }
        if (character == '\n') {
            line++;
            at_line_start = 1;
        }
    }
    if (!at_line_start) {
        putchar('\n');
    }
    fclose(source);
    return 1;
}

/* --all-phases: the whole compiler in one run, with the output of every
 * phase under its own heading: source (1), tokens (2), syntax tree (3),
 * symbol table and DAGs (4), TAC (5), CFG and optimization report (6), VM
 * code and the program's output (7). Stops after a phase with errors. */
static int run_all_phases(const char *source_path)
{
    Node *root;
    SymbolTable *table;
    TacProgram *tac;
    TacProgram *optimized;
    VmProgram *program;
    CodegenReport report;
    OptLog log;
    int code;

    printf("TORQUE compiler: all 7 phases of %s\n", source_path);
    phase_banner(1, "language and grammar: the TORQUE source program", "");
    printf("(language: docs/LANGUAGE_SPEC.md, grammar: docs/grammar.bnf)\n\n");
    if (!print_source(source_path)) {
        return EXIT_USAGE_ERROR;
    }

    phase_banner(2, "lexical analysis: the token stream", "--tokens");
    code = run_tokens(source_path);
    if (code != EXIT_OK) {
        return code;
    }

    phase_banner(3, "syntax analysis: the syntax tree built by the parser", "--parse-trace, --ast");
    code = parse_source(source_path, NULL, &root);
    if (code != EXIT_OK) {
        return code;
    }
    ast_print(root, stdout);

    phase_banner(4, "semantic analysis: symbol table and expression DAGs", "--symbols, --dag, --ast");
    table = semantic_analyze(root);
    if (diag_error_count() > 0) {
        ast_free(root);
        symtab_destroy(table);
        return stop_after_errors("semantic analysis");
    }
    symtab_print(table, stdout);
    printf("\n");
    dag_print_program(root, stdout);

    phase_banner(5, "intermediate code: three-address code (quadruples)", "--tac");
    tac = tac_generate(root, table);
    tac_print(tac, stdout);

    phase_banner(6, "optimization: basic blocks, CFG, original vs optimized TAC", "--cfg, --opt-tac, --opt-report");
    for (int index = 0; index < tac->function_count; index++) {
        Cfg *cfg = cfg_build(&tac->functions[index]);
        cfg_print(tac, cfg, stdout);
        printf("\n");
        cfg_free(cfg);
    }
    dag_print_blocks(tac, stdout);
    printf("\n");
    optimized = tac_generate(root, table);
    memset(&log, 0, sizeof log);
    optimize_program(optimized, &pass_options, &log);
    opt_print_report(tac, optimized, &pass_options, &log, stdout);
    opt_log_free(&log);
    tac_free(tac);

    phase_banner(7, "target code: TORQUE VM instructions, then the program runs", "--asm, --run");
    /* the TAC still points at the symbols, so the tree and the table are
     * freed only after code generation */
    program = codegen_generate(optimized, &report);
    codegen_print(program, optimized, &report, stdout);
    codegen_report_free(&report);
    tac_free(optimized);
    ast_free(root);
    symtab_destroy(table);
    printf("\nprogram output:\n");
    printf("------------------------------------------------------------------------\n");
    code = vm_run(program);
    vm_program_free(program);
    fflush(stdout);
    return code;
}

static const size_t MODE_COUNT = sizeof MODES / sizeof MODES[0];

/* Prints the usage text, listing every CLI flag of the contract. */
static void print_usage(FILE *out)
{
    fprintf(out, "usage: trqc <file.trq> [option]\n");
    fprintf(out, "       trqc <file.trq> [option] --passes=LIST\n");
    fprintf(out, "       trqc --help\n\n");
    fprintf(out, "TORQUE compiler. Options (at most one):\n");
    for (size_t index = 0; index < MODE_COUNT; index++) {
        fprintf(out, "  %-14s %s\n",
                MODES[index].flag != NULL ? MODES[index].flag : "",
                MODES[index].description);
    }
    fprintf(out, "\n  --passes=LIST  optimization passes for --opt-tac, --opt-report, --asm,\n"
                 "                 --run, --all-phases and the default mode: all (default), none, or a\n"
                 "                 comma-separated list of: fold, constprop, copyprop, cse,\n"
                 "                 dce, licm, jumps\n");
}

/* Returns the MODES entry whose flag equals text, or NULL if there is none. */
static const ModeInfo *find_mode(const char *text)
{
    for (size_t index = 0; index < MODE_COUNT; index++) {
        if (MODES[index].flag != NULL && strcmp(MODES[index].flag, text) == 0) {
            return &MODES[index];
        }
    }
    return NULL;
}

/* Returns the default-mode entry (the one with a NULL flag). */
static const ModeInfo *default_mode(void)
{
    return &MODES[MODE_COUNT - 1];
}

/* Reports a command-line error with a hint to see the usage text. */
static int usage_error(const char *message, const char *detail)
{
    fprintf(stderr, "trqc: error: %s '%s'\n", message, detail);
    fprintf(stderr, "Try 'trqc --help' for usage.\n");
    return EXIT_USAGE_ERROR;
}

int main(int argc, char **argv)
{
    const char *source_path = NULL;
    const ModeInfo *mode = NULL;

    opt_default_options(&pass_options);
    if (argc < 2) {
        print_usage(stderr);
        return EXIT_USAGE_ERROR;
    }

    for (int index = 1; index < argc; index++) {
        const char *arg = argv[index];
        if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            print_usage(stdout);
            return EXIT_OK;
        }
        if (strncmp(arg, "--passes=", 9) == 0) {
            if (!opt_parse_passes(arg + 9, &pass_options)) {
                return usage_error("unknown optimization pass list", arg + 9);
            }
            continue;
        }
        if (arg[0] == '-' && arg[1] != '\0') {
            const ModeInfo *found = find_mode(arg);
            if (found == NULL) {
                return usage_error("unknown option", arg);
            }
            if (mode != NULL) {
                return usage_error("only one option is allowed; extra option", arg);
            }
            mode = found;
        } else {
            if (source_path != NULL) {
                return usage_error("only one source file is allowed; extra file", arg);
            }
            source_path = arg;
        }
    }

    if (source_path == NULL) {
        fprintf(stderr, "trqc: error: no source file given\n");
        fprintf(stderr, "Try 'trqc --help' for usage.\n");
        return EXIT_USAGE_ERROR;
    }
    if (mode == NULL) {
        mode = default_mode();
    }

    errno = 0;
    FILE *source = fopen(source_path, "rb");
    if (source == NULL) {
        /* strerror gives the reason, e.g. "No such file or directory". */
        fprintf(stderr, "trqc: error: cannot open '%s': %s\n",
                source_path, errno != 0 ? strerror(errno) : "unknown error");
        return EXIT_USAGE_ERROR;
    }
    fclose(source);

    diag_set_file(source_path);
    return mode->run(source_path);
}
