# Phase 2 — Lexical analysis

The lexer (scanner) turns the bytes of a `.trq` file into **tokens**. Every token is a pair (token class, lexeme), plus its line:column position and, for literals, its value. Code: [src/lexer.c](../src/lexer.c), [src/token.h](../src/token.h), [src/token.c](../src/token.c). Demo command: `trqc <file.trq> --tokens`.

| BRIEF Phase 2 item | Where |
|---|---|
| Regular expressions for every token class | §1 |
| Finite state machines for token recognition | §2 (state diagrams and transition tables); `scan_*` functions in `lexer.c` |
| Tokens and lexemes identified | §3; `--tokens` output |
| Keywords, identifiers, operators, literals recognized (keywords reserved) | §2.1, §3; tests `lex_keywords`, `lex_identifiers`, `lex_numbers`, `lex_chars_strings`, `lex_operators` |
| Input buffering (two-buffer / sentinel scheme) | §4; `load_half`, `peek_char`, `advance_char`; test `lex_buffer_boundary` |
| Lexical errors handled | §5; tests `tests/invalid/lex_err_*` |

---

## 1. Regular expressions per token class
Let `letter = [A-Za-z]` and `digit = [0-9]`.

| Token class(es) | Regular expression | Notes |
|---|---|---|
| `IDENT` | `letter (letter \| digit \| _)*` | length ≤ 31, checked after the DFA accepts; reserved words are excluded by table lookup |
| keywords `KW_RPM` … `KW_NOT` (27) | `rpm \| fuel \| … \| not` | the same DFA as IDENT, then a table lookup |
| `INT_LIT` | `digit+` | value ≤ 2147483647 |
| `FLOAT_LIT` | `digit+ \. digit+` | must not overflow a double |
| `CHAR_LIT` | `' ( [^'\\\n] \| \\ [nt\\'0] ) '` | |
| `STRING_LIT` | `" ( [^"\\\n] \| \\ [nt\\"] )* "` | one line only |
| `PLUS MINUS STAR SLASH PERCENT` | `\+` `-` `\*` `/` `%` | |
| `ASSIGN` and compound | `=` `\+=` `-=` `\*=` `/=` `%=` | |
| `EQ NE LT LE GT GE` | `==` `!=` `<` `<=` `>` `>=` | |
| separators | `\(` `\)` `\[` `\]` `\{` `\}` `,` `;` `:` | |
| whitespace (skipped) | `[ \t\r\n]+` | |
| line comment (skipped) | `# ( [^\[\n] [^\n]* )?` | `#` not followed by `[` |
| block comment (skipped) | `#\[ ( [^\]] \| \]+ [^\]#] )* \]+ #` | ends at the first `]#`; doesn't nest |

**Conflict-resolution rules** (when more than one pattern could match):
1. **Longest match:** take the longest prefix that matches any pattern (`>=` not `>`; `roundx` not `rpm`).
2. **Priority:** if two patterns match the same longest lexeme, the earlier one wins. Keywords come before IDENT, so `rpm` is `KW_RPM`.
3. **Error rule:** a number immediately followed by a letter or `_` (`9mm`), or a `.` with no digit after it (`3.`), is a **malformed number** (one error), not two tokens. This is spec §2.3/§2.6.

---

## 2. Finite automata
Each token class is recognized by a hand-coded DFA. Each DFA is one `scan_*` function: a state is a position in the code, and a transition is a `peek_char` test followed by `advance_char`. `lexer_next` is the **start state**. It looks at the first character and jumps to the right DFA.

### 2.0 Start state (dispatcher) — `lexer_next`
| First character | Goes to |
|---|---|
| space, `\t`, `\r`, `\n`, `#` | skip whitespace / comments (§2.6), then start again |
| `A–Z a–z` | identifier DFA (§2.1) |
| `0–9` | number DFA (§2.2) |
| `'` | char DFA (§2.3) |
| `"` | string DFA (§2.4) |
| `+ - * / % = < > ( ) [ ] { } , ; :` | operator DFA (§2.5) |
| `!` | handled directly in `lexer_next`: `!=` gives `NE`, a lone `!` is an illegal character (§2.5) |
| end of input | emit `EOF` |
| anything else | error "illegal character", skip it, start again |

### 2.1 Identifier / keyword DFA — `scan_identifier`
```mermaid
stateDiagram-v2
    direction LR
    [*] --> S0
    S0 --> S1: letter
    S1 --> S1: letter / digit / _
    S1 --> [*]: other (accept, do not consume)
    note right of S1
      accept: if length > 31 then error "identifier too long"
      else look the lexeme up in RESERVED_WORDS:
      found means keyword token, not found means IDENT
    end note
```

### 2.2 Number DFA — `scan_number`
```mermaid
stateDiagram-v2
    direction LR
    [*] --> N0
    N0 --> INT: digit
    INT --> INT: digit
    INT --> DOT: "."
    DOT --> FRAC: digit
    FRAC --> FRAC: digit
    INT --> BAD: letter or _
    DOT --> BAD: letter or _
    FRAC --> BAD: letter or _
    BAD --> BAD: letter / digit / _
    INT --> [*]: other, accept INT_LIT
    FRAC --> [*]: other (incl. "."), accept FLOAT_LIT
    DOT --> [*]: other (incl. "."), error "malformed number"
    BAD --> [*]: other (incl. "."), error "malformed number"
```
Transition table (rows = states, columns = character classes; `*` = accepting state). "stop" means: do **not** consume the character; the token ends before it and the next token starts there.

| State | digit | `.` | letter / `_` | other |
|---|---|---|---|---|
| N0 | INT | — | — | — |
| INT* | INT | DOT | BAD | stop: accept INT_LIT |
| DOT | FRAC | stop: error "malformed number" | BAD | stop: error "malformed number" |
| FRAC* | FRAC | stop: accept FLOAT_LIT | BAD | stop: accept FLOAT_LIT |
| BAD | BAD | stop: error "malformed number" | BAD | stop: error "malformed number" |

Examples (test `lex_err_malformed_number`): `3._` is one malformed FLOAT_LIT; `3..5` is malformed `3.`, then an illegal character `.`, then INT_LIT `5`; `1.2.3` is FLOAT_LIT `1.2`, illegal `.`, INT_LIT `3`; `3.+1` is malformed `3.`, then `+`, then `1`.

The integer value is accumulated while scanning, in a 64-bit variable that stops growing after it passes 2147483647 (range error, no overflow). The float value comes from `strtod` on the lexeme. If the result is infinity, that's "float literal out of range". A literal too *small* to represent (e.g. `0.000…0001` with hundreds of zeros) silently underflows to `0` or a denormal; that is not an error, because the spec only forbids values that become infinity.

### 2.3 Char-literal DFA — `scan_char`
```mermaid
stateDiagram-v2
    direction LR
    [*] --> C0
    C0 --> C1: "'"
    C1 --> C2: any char except ' \ newline
    C1 --> ESC: "\"
    ESC --> C2: n t \ ' 0
    ESC --> C2: other (error "invalid escape")
    ESC --> ERR2: newline or EOF (error "unterminated")
    C2 --> [*]: "'" (accept CHAR_LIT)
    C1 --> ERR1: "'" (error "empty character literal")
    C1 --> ERR2: newline or EOF (error "unterminated")
    C2 --> SKIP: other
    SKIP --> SKIP: any except ' newline EOF
    SKIP --> [*]: "'" (error "multi-character character literal")
    SKIP --> [*]: newline or EOF (error "unterminated")
```

### 2.4 String-literal DFA — `scan_string`
```mermaid
stateDiagram-v2
    direction LR
    [*] --> Q0
    Q0 --> BODY: double quote
    BODY --> BODY: any except double quote, backslash, newline
    BODY --> ESC: backslash
    ESC --> BODY: n t backslash or double quote (decoded)
    ESC --> BODY: other (error "invalid escape")
    BODY --> [*]: double quote (accept STRING_LIT)
    BODY --> [*]: newline or EOF (error "unterminated string literal")
```
The decoded value (escapes replaced) is built at the same time as the raw lexeme.

### 2.5 Operators — `scan_operator`, `one_or_two`
Every operator that may be followed by `=` uses the same two-state DFA (`one_or_two`):

| State | `=` | other |
|---|---|---|
| after `+` | accept `PLUS_ASSIGN` | accept `PLUS` (don't consume) |
| after `<` | accept `LE` | accept `LT` |
| after `=` | accept `EQ` | accept `ASSIGN` |
| after `!` | accept `NE` | error "illegal character '!'" |

and the same for `- * / % >`. Separators `( ) [ ] { } , ; :` are one-state DFAs. The `!` row is not handled by `one_or_two`: `!` alone is not a TORQUE operator, so `lexer_next` handles `!` itself (if `=` follows it returns `NE`, otherwise it reports the illegal character and skips it).

### 2.6 Comments — `skip_whitespace_and_comments`, `skip_block_comment`
```mermaid
stateDiagram-v2
    direction LR
    [*] --> H: "#"
    H --> LINE: any except "[" newline EOF
    H --> [*]: newline / EOF (empty line comment)
    LINE --> LINE: any except newline
    LINE --> [*]: newline / EOF
    H --> BLOCK: "["
    BLOCK --> BLOCK: any except "]"
    BLOCK --> CLOSE1: "]"
    CLOSE1 --> CLOSE1: "]"
    CLOSE1 --> BLOCK: any except "]" "#"
    CLOSE1 --> [*]: "#" (comment ends)
    BLOCK --> [*]: EOF (error "unterminated block comment")
```

---

## 3. Tokens and lexemes
Each `Token` (`token.h`) records:
- `type`: one of 58 token classes, or `EOF`;
- `lexeme`: the exact source text;
- `line` and `column`: the position of the first character;
- `value`: the literal's value (`int_value`, `float_value` or `char_value`);
- `string_value` and `string_length`: the decoded string, for `STRING_LIT`.

The value is computed **in the lexer**, so later phases never re-parse lexemes. `lexeme_length` is stored too, because a literal may legally contain a raw NUL byte (test `lex_nul_in_literals`), so `strlen` would be wrong.

When printing, every byte outside printable ASCII (32–126), such as a tab, CR, NUL or a byte ≥ 0x80, is shown as `\xHH`, so the listing is always plain readable text. For example `"tab<TAB>here"` prints as `"tab\x09here"`.

This display is for reading, not a reversible encoding: the backslash itself is printed as it is. So the source text `"a\\xFFb"` (a real `\\` escape followed by `xFFb`) and `"a\<byte 0xFF>b"` both print as `"a\\xFFb"`. The value column tells them apart: the decoded lengths are 6 and 3. Similarly, `'\<byte 0x01>'` (test `lex_err_bad_escape_bytes`) prints as `'\\x01'`, and the error line above it names the real byte: "backslash followed by byte 0x01".

`--tokens` prints one token per line: position, class, lexeme, then for literals the value (string literals show their decoded length). Real output for the start of [examples/01_data_types.trq](../examples/01_data_types.trq), whose first three lines are comments:
```
4:1       KW_ENGINE       engine
4:8       KW_NEUTRAL      neutral
4:16      KW_IGNITE       ignite
4:22      LPAREN          (
4:23      RPAREN          )
4:25      LBRACE          {
5:5       KW_RPM          rpm
5:11      IDENT           tank
5:17      ASSIGN          =
5:19      INT_LIT         30  = 30
5:21      SEMICOLON       ;
```
Keywords are **reserved tokens**, never identifiers. Test `lex_keywords` shows all 27 as `KW_*`, while near-misses such as `rpmx`, `Rpm`, `STEER`, `steer_`, `ignited` are `IDENT`.

---

## 4. Input buffering: two buffers with sentinels
The textbook scheme from the Dragon Book (§3.2), implemented in `lexer.c`:

```
 buffer:  [ half A : 4096 bytes ][S][ half B : 4096 bytes ][S]
                ^forward                                  S = sentinel '\0'
```
- `load_half` reads up to 4096 bytes into one half with **one** `fread` call, and writes the sentinel byte `'\0'` right after the bytes it read. If it reads fewer than 4096 bytes, the file ends there, and `data_end` remembers that position.
- `peek_char` returns the byte at `forward`. Only when that byte is `'\0'` does it look more closely, which saves an end-of-buffer test on every character. A `'\0'` is one of three things:
  1. the sentinel at the end of half A: load half B and continue there;
  2. the sentinel at the end of half B: load half A and continue there;
  3. `forward == data_end`: real **end of input**.

  Any other `'\0'` is a NUL byte in the source text. Between tokens it is reported as an illegal character (test `lex_err_illegal_bytes`); inside a string or char literal it is just a character (test `lex_nul_in_literals`).
- `advance_char` consumes the byte, updates line:column, and appends it to the current lexeme.
- **Why one character of lookahead is enough.** Every TORQUE token can be recognized with at most one character of lookahead (`peek_char`), so the scanner never needs to move `forward` backwards ("retract").
- **Why the lexeme is copied as it is scanned.** The lexeme is copied into a growable buffer (`StrBuf`) as it is scanned, instead of being kept as a pair of pointers into the buffer. A lexeme may be longer than one half: a 5000-character string, or a comment. If it were only pointers, the start of the lexeme would be overwritten when that half is reloaded.

**Tests.**
- `lex_buffer_boundary` is ~17 KB (17022 bytes): tokens, a 5000-character string literal and a 6000-character comment cross the half boundaries several times.
- The whole suite was also run with the lexer compiled with `-DLEXER_BUFFER_HALF=1, 2, 3, 4, 7` (and again with 1 and 3 after the gate fixes). With halves that small, almost every token crosses a reload. Every test passed at every size (55/55 in the final run).
- **Read errors.** If `fread` fails (`ferror`), `load_half` reports `error while reading the source file` (a LEX error, so the compile fails) and the input ends where the read stopped.

---

## 5. Lexical errors and recovery
Every error is reported as `file:line:col: error[LEX]: message`, at the position where the bad lexeme starts (for an invalid escape: at the backslash). The scanner then **recovers** and continues. After the last token, `main.c` prints `trqc: N errors; stopped after lexical analysis` and exits with code 1.

| Error | Message | Recovery | Test |
|---|---|---|---|
| Illegal character | `illegal character '@'` / `illegal character (byte 0x00)` | skip the byte | `lex_err_illegal_char`, `lex_err_illegal_bytes` |
| Identifier too long | `identifier too long (63 characters, maximum is 31)` | still return an IDENT | `lex_err_ident_too_long` |
| Integer out of range | `integer literal out of range (maximum is 2147483647)` | INT_LIT with value 0 | `lex_err_int_range` |
| Float out of range | `float literal out of range` | FLOAT_LIT with value 0 | `lex_err_float_range` |
| Malformed number | `malformed number '9mm'` | consume the whole word; literal with value 0 | `lex_err_malformed_number` |
| Empty char literal | `empty character literal` | CHAR_LIT with value 0 | `lex_err_char_empty` |
| Multi-character char literal | `multi-character character literal` | skip to the closing `'` | `lex_err_char_multi` |
| Unterminated char literal | `unterminated character literal` | stop at the end of the line | `lex_err_char_unterminated` |
| Unterminated string | `unterminated string literal` | stop at the end of the line | `lex_err_string_unterminated` |
| Invalid escape | `invalid escape sequence '\q'` / `invalid escape sequence (backslash followed by byte 0x01)` | keep the character | `lex_err_bad_escape`, `lex_err_bad_escape_bytes`, `lex_err_escape_flood` |
| Unterminated block comment | `unterminated block comment` | end of input | `lex_err_comment_unterminated` |
| Too many errors | `trqc: too many errors (100), stopping` | the lexer returns EOF | `lex_err_flood` |

Real output for `tests/invalid/lex_err_recovery.trq`, which has five different errors. Scanning continues after each one:
```
3:5       KW_RPM          rpm
tests/invalid/lex_err_recovery.trq:3:9: error[LEX]: malformed number '9lives'
3:9       INT_LIT         9lives  = 0
3:16      ASSIGN          =
tests/invalid/lex_err_recovery.trq:3:18: error[LEX]: integer literal out of range (maximum is 2147483647)
3:18      INT_LIT         2147483648  = 0
...
tests/invalid/lex_err_recovery.trq:4:16: error[LEX]: unterminated string literal
4:16      STRING_LIT      "unterminated;  (length 13)
...
tests/invalid/lex_err_recovery.trq:5:13: error[LEX]: multi-character character literal
5:13      CHAR_LIT        'xy'  = 0
...
tests/invalid/lex_err_recovery.trq:6:12: error[LEX]: illegal character '@'
6:14      IDENT           c
...
trqc: 5 errors; stopped after lexical analysis
```

**CR inside literals (Windows line endings).** Outside literals, a CR is just whitespace, so CRLF files scan normally (test `lex_whitespace_crlf`). Inside a literal, the spec (§2.6) only forbids a newline (LF), so a CR is an ordinary character. An unterminated string on a CRLF line, `"abc<CR><LF>`, therefore reports `unterminated string literal` with the lexeme `"abc\x0D` (length 4). A backslash at the end of such a line, `"ab\<CR><LF>`, gives two errors: `invalid escape sequence (backslash followed by byte 0x0D)`, then `unterminated string literal`. This follows the frozen spec exactly. Making CR end a literal would be a spec change.

**Error cap.** After 100 errors the lexer stops (`DIAG_MAX_ERRORS`). This protects against a binary file that would otherwise produce thousands of messages (tests `lex_err_flood`, `lex_err_binary_junk`). The cap is also checked *inside* a string literal, so a single string with 500 bad escapes stops after 100 messages (test `lex_err_escape_flood`). `diag_error` itself ignores any error after the cap, so no phase can print more than 100.

---

## 6. How the expected outputs were checked
Each golden file in `tests/expected/lex_*.tokens.out` and `tests/examples/*.tokens.out` was checked in two independent ways:
1. **Against a second scanner.** During development, a separate throwaway reference scanner was written in Python directly from the spec's regular expressions. Its output was compared with `trqc --tokens`. After the Phase 2 gate fixes the comparison was repeated: the two agree byte-for-byte on all 43 test and example files (the only normalisation is the CR of Windows line endings, which the test runner also ignores).
2. **By hand.** The small files were read by hand: positions, maximal munch, escape values and recovery order.
