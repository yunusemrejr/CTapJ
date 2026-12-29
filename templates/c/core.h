/* core.h - what @@{app.name|comment} can do.
 *
 * Every ability is a plain function: named text values in, new text out. commands[]
 * describes them, so the interface can list, document and call them. To add your own:
 * write a function in core.c, then add an entry to commands[]. */
#ifndef CORE_H
#define CORE_H
#include "util.h"

typedef struct { const char *name, *label, *type, *fallback, *choices; } Param;   /* choices: "a,b,c" */
/* Returns text to free(), or NULL with *error set (also to free()). */
typedef char *(*Ability)(const Args *a, char **error);
typedef struct { const char *id, *name, *title, *help; Ability run; Param params[6]; } Command;

extern const Command commands[];
extern const int command_count;

const Command *find_command(const char *id_or_name);
char *run(const char *id, const Args *args, char **error);   /* fills in defaults, then calls the ability */
#endif
