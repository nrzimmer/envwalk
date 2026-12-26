#include <ctype.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#include "dotenv.h"
#include "nob.h"
#include "path.h"
#include "state.h"

bool is_valid_key(const String_View key) {
    if (key.count == 0 || isdigit((unsigned char) key.data[0]))
        return false;
    for (size_t i = 0; i < key.count; ++i) {
        const char c = key.data[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
            return false;
    }
    return !sv_eq(key, sv_from_cstr(STATE_VAR));
}

static bool is_comment(const String_View line) {
    return sv_starts_with(line, sv_from_cstr("#")) || sv_starts_with(line, sv_from_cstr("//"));
}

// Drops the `export` of `export KEY=value`.
static String_View chop_export(const String_View line) {
    String_View rest = line;
    if (!sv_chop_prefix(&rest, sv_from_cstr("export")) || rest.count == 0 || !isspace((unsigned char) rest.data[0]))
        return line;
    rest = sv_trim_left(rest);
    return sv_starts_with(rest, sv_from_cstr("=")) ? line : rest; // a key named "export"
}

// Cuts a comment, a '#' after a space, and the spaces around the value. Single quotes are
// part of the value, but a '#' between them doesn't start a comment.
static String_View unquoted_value(String_View value) {
    size_t i = value.count - sv_trim_left(value).count;
    if (i < value.count && value.data[i] == '\'') {
        const char *close = memchr(value.data + i + 1, '\'', value.count - i - 1);
        if (close != nullptr)
            i = close - value.data + 1;
    }
    for (; i < value.count; ++i) {
        if (value.data[i] == '#' && i > 0 && isspace((unsigned char) value.data[i - 1])) {
            value.count = i;
            break;
        }
    }
    return sv_trim(value);
}

// Reads a value in double quotes, which may span lines. `*text` starts at the opening quote
// and, on success, is left at the line after the closing one. Backslash escapes the same
// characters as in the shell. Returns false if the quotes are not properly closed.
static bool quoted_value(String_View *text, String_Builder *value) {
    size_t i = 1;
    for (; i < text->count && text->data[i] != '"'; ++i) {
        if (text->data[i] == '\\' && i + 1 < text->count && strchr("\"\\$`", text->data[i + 1]) != nullptr
            && text->data[i + 1] != '\0')
            ++i;
        sb_append(value, text->data[i]);
    }
    if (i >= text->count)
        return false;

    String_View rest = sv_from_parts(text->data + i + 1, text->count - i - 1);
    const String_View after = sv_trim(sv_chop_by_delim(&rest, '\n'));
    if (after.count > 0 && !is_comment(after))
        return false;
    *text = rest;
    return true;
}

bool parse_dotenv(Variables *variables, const Path folder) {
    if (get_path_type(folder) != PT_DIR)
        return false;
    Defer(String_Builder) sb = {0};
    Defer(String_Builder) filepath = sb_from_path_with_file(folder, sv_from_cstr(".env"));

    // Nothing to load, not an error. Python virtualenvs are often a folder named .env.
    struct stat st;
    if (stat(filepath.data, &st) != 0) {
        if (errno == ENOENT || errno == ENOTDIR)
            return true;
        nob_log(NOB_ERROR, "Could not read file %s: %s", filepath.data, strerror(errno));
        return false;
    }
    if (!S_ISREG(st.st_mode))
        return true;

    if (!read_entire_file(filepath.data, &sb))
        return false;
    String_View sv = sb_to_sv(sb);
    size_t line_number = 0;
    const char *counted = sv.data; // up to where line_number is right
    while (sv.count > 0) {
        for (; counted < sv.data; ++counted)
            line_number += *counted == '\n';
        const char *end = sv.data + sv.count;
        String_View line = sv_trim(sv_chop_by_delim(&sv, '\n'));

        if (line.count == 0 || is_comment(line))
            continue;

        line = chop_export(line);
        const String_View key = sv_trim(sv_chop_by_delim(&line, '='));
        if (line.count == 0) {
            nob_log(NOB_WARNING, "%s:%zu: missing value", filepath.data, line_number + 1);
            continue;
        }

        if (!is_valid_key(key)) {
            nob_log(NOB_ERROR, "%s:%zu: invalid variable name, line ignored", filepath.data, line_number + 1);
            continue;
        }

        String_View value = sv_trim_left(line);
        Defer(String_Builder) unescaped = {0};
        const bool quoted = sv_starts_with(value, sv_from_cstr("\""));
        if (quoted) {
            String_View text = sv_from_parts(value.data, end - value.data);
            if (!quoted_value(&text, &unescaped)) {
                nob_log(NOB_ERROR, "%s:%zu: quotes not closed at the end of the value, line ignored",
                        filepath.data, line_number + 1);
                continue;
            }
            sv = text;
            value = unescaped.count > 0 ? sb_to_sv(unescaped) : sv_from_cstr("");
        } else {
            // With the space before it, if any: "KEY= # comment" has no value.
            value = unquoted_value(line);
            if (value.count == 0) {
                nob_log(NOB_WARNING, "%s:%zu: missing value", filepath.data, line_number + 1);
                continue;
            }
        }

        if (value.count > 0 && memchr(value.data, '\0', value.count) != nullptr) {
            nob_log(NOB_ERROR, "%s:%zu: null character in the value, line ignored", filepath.data, line_number + 1);
            continue;
        }

        const KeyValuePair *found = nullptr;
        for (size_t i = 0; i < variables->count; ++i) {
            if (sv_eq(variables->items[i].key, key)) {
                found = &variables->items[i];
                break;
            }
        }

        if (found) {
            nob_log(NOB_WARNING, "%s:%zu: %.*s is already set by %.*s", filepath.data, line_number + 1,
                    (int) key.count, key.data, (int) found->path.count, found->path.data);
            continue;
        }

        const KeyValuePair kv = {key, value, sv_from_cstr(filepath.data)};
        da_append(variables, kv);
        if (unescaped.items != nullptr) {
            da_append(&variables->backings, unescaped.items);
            unescaped = (String_Builder){0};
        }
    }
    // Keep the backing buffers alive: kv.key/value point into `sb` or `unescaped`, kv.path
    // into `filepath`. Variables_free releases them.
    da_append(&variables->backings, sb.items);
    da_append(&variables->backings, filepath.items);
    sb = (String_Builder){0};       // ownership moved into variables->backings
    filepath = (String_Builder){0};
    return true;
}

void Variables_free(Variables *variables) {
    for (size_t i = 0; i < variables->backings.count; ++i)
        free(variables->backings.items[i]);
    da_free(variables->backings);
    da_free(*variables);
    *variables = (Variables) {0};
}
