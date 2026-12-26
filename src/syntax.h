/* syntax.h - what the editor knows about file types: colouring, words, comment marks. */
#ifndef CTAPJ_SYNTAX_H
#define CTAPJ_SYNTAX_H
#include "base.h"

typedef enum { SY_TEXT, SY_KEYWORD, SY_STRING, SY_NUMBER, SY_COMMENT, SY_FUNC, SY_TYPE, SY_TAG, SY_PUNCT } TokenKind;
typedef enum { L_PLAIN, L_C, L_CPP, L_JAVA, L_JS, L_TS, L_GO, L_RUST, L_PHP, L_PYTHON, L_JSON, L_HTML, L_CSS, L_YAML, L_INI, L_SHELL, L_SQL, L_MARKDOWN, L_DOCKER, L_BATCH, L_COUNT } SynLang;

typedef struct {
    const char *name;
    const char *keywords, *types;       /* space-separated word lists */
    const char *line_comment;           /* NULL when the language has none */
    const char *block_open, *block_close;
    const char *quotes;                 /* characters that start a string */
    bool braces;                        /* uses { } blocks: indentation and bracket checks */
} SynInfo;
extern const SynInfo SYN[L_COUNT];

SynLang syn_for_path(const char *path);
/* Colours one line. kinds receives one TokenKind per byte. state is what the previous line
 * left open (0 = nothing); the return value belongs to the next line. */
int syn_line(SynLang lang, int state, const char *s, int n, u8 *kinds);
bool syn_is_word(char c);
#endif
