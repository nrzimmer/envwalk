// Need this because i am using c23
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700

#include <limits.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>

#define NOB_IMPLEMENTATION
#include "nob.h"
#undef NOB_IMPLEMENTATION

#include "path.h"
#include "config.h"
#include "dotenv.h"
#include "cli.h"
#include "stack_trace.h"

static int run(StringList *unsets) {
    Defer(Path) pwd = get_pwd();
    const size_t pwd_count = pwd.count;
    Defer(Variables) dot_env = {0};
    int rc = 0;
    while (pwd.count > 0) {
        if (is_path_allowed(pwd)) {
            if (!parse_dotenv(&dot_env, pwd)) {
                Defer(String_Builder) sb = sb_from_path(pwd, true);
                nob_log(NOB_ERROR, "Failed to parse .env file at %s", sb.data);
                rc = 1;
                break;
            }
        }
        --pwd.count;
    }
    pwd.count = pwd_count;
    if (rc != 0)
        return rc;

    if (unsets != nullptr) {
        for (size_t i = 0; i < unsets->count; ++i) {
            bool found = false;
            for (size_t j = 0; j < dot_env.count; ++j) {
                if (strncmp(unsets->items[i], dot_env.items[j].key.data, dot_env.items[j].key.count) == 0) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                printf("unset %s\n", unsets->items[i]);
            }
        }
    }

    for (size_t i = 0; i < dot_env.count; ++i) {
        const String_View value = dot_env.items[i].value;
        if (value.count > 0 && value.data[0] == '~') {
            Defer(Path) path = path_from_sv(value);
            Defer(String_Builder) sb = sb_from_path(path, true);
            printf("export "SV_Fmt"=\"%s\"\n", SV_Arg(dot_env.items[i].key), sb.data);
        } else {
            Defer(char) *value_str = strndup(value.data, value.count);
            printf("export "SV_Fmt"=\"%s\"\n", SV_Arg(dot_env.items[i].key), value_str);
        }
    }

    return 0;
}

int chpwd(Path old_path) {
    // First we need to traverse the old_path back until we find a common folder with the current path
    // If there is an allowed folder in each partial path, we need to unset the variables on that folder env

    Defer(Path) pwd = get_pwd();

    const size_t max = old_path.count < pwd.count ? old_path.count : pwd.count;
    size_t same = 0;
    for (size_t i = 0; i < max; ++i) {
        if (nob_sv_eq(old_path.items[i], pwd.items[i])) {
            same = i + 1;
        } else {
            break;
        }
    }

    StringList *unset = calloc(1, sizeof(StringList));

    const size_t old_count = old_path.count;
    while (old_path.count > same) {
        if (is_path_allowed(old_path)) {
            Defer(Variables) dot_env = {0};
            if (parse_dotenv(&dot_env, old_path)) {
                for (size_t j = 0; j < dot_env.count; ++j) {
                    da_append(unset, strndup(dot_env.items[j].key.data, dot_env.items[j].key.count));
                }
            }
        }
        --old_path.count;
    }
    old_path.count = old_count;

    // Now we run normally to set all the variables in current path
    // This may be unnecessary because it will be run before the next command too
    const int rc = run(unset);

    for (size_t i = 0; i < unset->count; ++i)
        free(unset->items[i]);
    da_free(*unset);
    free(unset);
    return rc;
}

extern const char _binary_hook_zsh_start[];
extern const char _binary_hook_zsh_end[];

static void hook_zsh(const Path bin) {
    const size_t size = _binary_hook_zsh_end - _binary_hook_zsh_start;
    Defer(char) *format = strndup(_binary_hook_zsh_start, size);
    Defer(String_Builder) sb = sb_from_path(bin, true);
    printf(format, sb.data, sb.data);
}

extern const char _binary_hook_bash_start[];
extern const char _binary_hook_bash_end[];

static void hook_bash(const Path bin) {
    const size_t size = _binary_hook_bash_end - _binary_hook_bash_start;
    Defer(char) *format = strndup(_binary_hook_bash_start, size);
    Defer(String_Builder) sb = sb_from_path(bin, true);
    printf(format, sb.data, sb.data);
}

int hook(const Path bin, const String_View str) {
    const Shell shell = parse_shell(str);
    switch (shell) {
        case ZSH:
            hook_zsh(bin);
            return 0;
        case BASH:
            hook_bash(bin);
            return 0;
        default:
            fprintf(stderr, "Unsupported shell: "SV_Fmt"\n", SV_Arg(str));
            return 1;
    }
}

// Path of the running executable. argv[0] is not enough: when envwalk is found through
// $PATH it is just "envwalk", which would be resolved against the current directory.
static char *get_exe_path(const char *argv0) {
    char buf[PATH_MAX];
    const ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf));
    if (len > 0 && (size_t) len < sizeof(buf))
        return strndup(buf, len);
    return strdup(argv0);
}

int main(const int argc, const char **argv) {
    setup_handler();
    Defer(Params) *params = parse_params(argc, argv);

    if (params->action == RUN || params->action == CHPWD)
        nob_minimal_log_level = NOB_ERROR;

    if (params->action == ALLOW || params->action == DENY)
        lock_config();

    parse_config();

    if (argc <= 2 && (params->action == ALLOW || params->action == DENY)) {
        params->path = get_pwd();
    }

    int rc;
    switch (params->action) {
        case ALLOW:
            rc = allow_path(params->path);
            break;
        case DENY:
            rc = deny_path(params->path);
            break;
        case LIST:
            rc = list_paths();
            break;
        case RUN:
            rc = run(nullptr);
            break;
        case CHPWD:
            rc = chpwd(params->path);
            break;
        case HOOK: {
            Defer(char) *exe = get_exe_path(argv[0]);
            Defer(Path) bin = path_from_cstr(exe);
            rc = hook(bin, params->text);
            break;
        }
        case HELP:
        default:
            UNREACHABLE("This should not happen...");
    }

    Config_free();
    return rc;
}
