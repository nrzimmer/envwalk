#include <stdlib.h>
#include <string.h>

#include "state.h"
#include "string_utils.h"

// STATE_VAR is a list of NAME or NAME=<previous value in hex>, separated by ':'. A NAME
// alone was not set before. It lives in the environment, and not in a file, so that each
// shell has its own and child shells inherit it along with the variables.

typedef struct {
    String_View name;
    char *previous; // nullptr if the variable was not set
} SavedVar;

typedef struct {
    SavedVar *items;
    size_t count;
    size_t capacity;
} SavedVars;

static void SavedVars_free(SavedVars *saved) {
    for (size_t i = 0; i < saved->count; ++i)
        free(saved->items[i].previous);
    da_free(*saved);
    *saved = (SavedVars) {0};
}

static int hex_digit(const char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static char *hex_decode(const String_View hex) {
    if (hex.count % 2 != 0)
        return nullptr;
    char *str = malloc(hex.count / 2 + 1);
    NOB_ASSERT(str != nullptr);
    for (size_t i = 0; i < hex.count; i += 2) {
        const int high = hex_digit(hex.data[i]);
        const int low = hex_digit(hex.data[i + 1]);
        if (high < 0 || low < 0 || high + low == 0) {
            free(str);
            return nullptr;
        }
        str[i / 2] = (char) (high * 16 + low);
    }
    str[hex.count / 2] = '\0';
    return str;
}

static const SavedVar *find_saved(const SavedVars *saved, const String_View name) {
    for (size_t i = 0; i < saved->count; ++i) {
        if (sv_eq(saved->items[i].name, name))
            return &saved->items[i];
    }
    return nullptr;
}

static bool is_wanted(const Variables *vars, const String_View name) {
    for (size_t i = 0; i < vars->count; ++i) {
        if (sv_eq(vars->items[i].key, name))
            return true;
    }
    return false;
}

// The names in the result point into `state`. Entries that don't make sense are ignored.
static SavedVars parse_state(const char *state) {
    SavedVars saved = {0};
    String_View sv = sv_from_cstr(state);
    while (sv.count > 0) {
        String_View entry = sv_chop_by_delim(&sv, ':');
        const bool had_value = memchr(entry.data, '=', entry.count) != nullptr;
        const String_View name = sv_chop_by_delim(&entry, '=');
        if (!is_valid_key(name) || find_saved(&saved, name) != nullptr)
            continue;
        char *previous = nullptr;
        if (had_value && (previous = hex_decode(entry)) == nullptr)
            continue;
        const SavedVar var = {name, previous};
        da_append(&saved, var);
    }
    return saved;
}

static void append_state(String_Builder *sb, const String_View name, const char *previous) {
    if (sb->count > 0)
        sb_append(sb, ':');
    sb_append_buf(sb, name.data, name.count);
    if (previous == nullptr)
        return;
    sb_append(sb, '=');
    for (const char *c = previous; *c != '\0'; ++c) {
        sb_append(sb, "0123456789abcdef"[(unsigned char) *c >> 4]);
        sb_append(sb, "0123456789abcdef"[(unsigned char) *c & 15]);
    }
}

void print_quoted(FILE *out, const String_View str) {
    fputc('\'', out);
    for (size_t i = 0; i < str.count; ++i) {
        if (str.data[i] == '\'')
            fputs("'\\''", out);
        else
            fputc(str.data[i], out);
    }
    fputc('\'', out);
}

static void print_export(FILE *out, const String_View name, const String_View value) {
    fprintf(out, "export "SV_Fmt"=", SV_Arg(name));
    print_quoted(out, value);
    fputc('\n', out);
}

// `~` and `~/...` start with the home directory; anything else, like `~1.2`, is a value.
static void print_variable(FILE *out, const KeyValuePair *var) {
    const String_View value = var->value;
    const char *home = getenv("HOME");
    if (home == nullptr || value.count == 0 || value.data[0] != '~' || (value.count > 1 && value.data[1] != '/')) {
        print_export(out, var->key, value);
        return;
    }
    Defer(String_Builder) sb = {0};
    sb_append_cstr(&sb, home);
    sb_append_buf(&sb, value.data + 1, value.count - 1);
    print_export(out, var->key, sb_to_sv(sb));
}

void print_changes(FILE *out, const Variables *vars) {
    const char *old_state = getenv(STATE_VAR);
    Defer(SavedVars) saved = parse_state(old_state != nullptr ? old_state : "");

    for (size_t i = 0; i < saved.count; ++i) {
        const SavedVar *var = &saved.items[i];
        if (is_wanted(vars, var->name))
            continue;
        if (var->previous != nullptr)
            print_export(out, var->name, sv_from_cstr(var->previous));
        else
            fprintf(out, "unset "SV_Fmt"\n", SV_Arg(var->name));
    }

    Defer(String_Builder) state = {0};
    for (size_t i = 0; i < vars->count; ++i) {
        const String_View key = vars->items[i].key;
        const SavedVar *var = find_saved(&saved, key);
        if (var != nullptr) {
            append_state(&state, key, var->previous);
        } else {
            Defer(char) *name = strndup(key.data, key.count);
            append_state(&state, key, getenv(name));
        }
        print_variable(out, &vars->items[i]);
    }

    if (state.count > 0) {
        const String_View new_state = sb_to_sv(state);
        if (old_state == nullptr || !sv_eq(new_state, sv_from_cstr(old_state)))
            print_export(out, sv_from_cstr(STATE_VAR), new_state);
    } else if (old_state != nullptr) {
        fprintf(out, "unset "STATE_VAR"\n");
    }
}
