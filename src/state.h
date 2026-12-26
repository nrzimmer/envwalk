#ifndef ENVWALK_STATE_H
#define ENVWALK_STATE_H

#include "dotenv.h"

// Exported by envwalk itself: which variables it has set in this shell, and what they
// were before. See print_changes().
#define STATE_VAR "ENVWALK_STATE"

// Prints `str` as a single shell word, in single quotes, so that nothing in it is
// interpreted when the output is evaluated.
void print_quoted(FILE *out, String_View str);

// Prints the shell commands that take the current environment to the one described by
// `vars`: variables set earlier by envwalk that are no longer wanted get their previous
// value back, or are unset if they had none, and the wanted ones are exported.
void print_changes(FILE *out, const Variables *vars);

#endif
