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
#include "state.h"

// Prints the shell commands that load the .env files of the current directory and its
// parents, and unload what was loaded elsewhere.
static int run(void) {
    Defer(Path) pwd = get_pwd();
    Defer(Variables) dot_env = {0};
    int rc = 0;
    while (true) {
        if (is_path_allowed(pwd) && !parse_dotenv(&dot_env, pwd)) {
            // Go on with the others: one bad file must not keep old variables loaded.
            Defer(String_Builder) sb = sb_from_path(pwd, true);
            nob_log(NOB_ERROR, "Failed to load the .env file at %s", sb.data);
            rc = 1;
        }
        if (pwd.count == 0) // the root itself was the last one
            break;
        free((void *) pwd.items[--pwd.count].data);
        pwd.type = PT_UNKNOWN; // the parent exists even if this directory was removed
    }

    print_changes(stdout, &dot_env);
    return rc;
}

extern const char _binary_hook_zsh_start[];
extern const char _binary_hook_zsh_end[];

// The hook scripts are printf formats that take the quoted path of this executable.
static void print_hook(const char *start, const char *end, const char *bin) {
    Defer(char) *format = strndup(start, end - start);
    char *quoted = nullptr;
    size_t size = 0;
    FILE *out = open_memstream(&quoted, &size);
    NOB_ASSERT(out != nullptr);
    print_quoted(out, sv_from_cstr(bin));
    fclose(out);
    printf(format, quoted);
    free(quoted);
}

extern const char _binary_hook_bash_start[];
extern const char _binary_hook_bash_end[];

static int hook(const char *bin, const String_View str) {
    const Shell shell = parse_shell(str);
    switch (shell) {
        case ZSH:
            print_hook(_binary_hook_zsh_start, _binary_hook_zsh_end, bin);
            return 0;
        case BASH:
            print_hook(_binary_hook_bash_start, _binary_hook_bash_end, bin);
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

    if (params->action != HOOK) // runs at every shell start and needs nothing from it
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
        case CHPWD: // printed by the hooks of older versions, which run it with the old path
            rc = run();
            break;
        case HOOK: {
            Defer(char) *exe = get_exe_path(argv[0]);
            rc = hook(exe, params->text);
            break;
        }
        case HELP:
        default:
            UNREACHABLE("This should not happen...");
    }

    Config_free();
    return rc;
}
