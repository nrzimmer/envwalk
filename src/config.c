#define _DEFAULT_SOURCE
#define _XOPEN_SOURCE 700

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config.h"
#include "nob.h"
#include "path.h"

static Path config_path;

typedef struct PathList {
    Path *items;
    size_t count;
    size_t capacity;
} PathList;

typedef struct {
    PathList allowed_paths;
} Config;

static Config config = {0};

// (Re)sets `config_path` to ~/.config/, creating the directory if it does not
// exist. A missing config directory is the normal first-run case; failing to
// create it is fatal, since envwalk cannot read or persist its allowlist.
static void ensure_config_dir(void) {
    Path_free(&config_path);
    config_path = path_from_cstr("~/.config/");
    NOB_ASSERT(config_path.count > 0 && "config_path not set");

    if (config_path.type == PT_DIR)
        return;

    Defer(String_Builder) sb_config_dir = sb_from_path(config_path, true);
    if (!mkdir_if_not_exists(sb_config_dir.data)) {
        nob_log(NOB_ERROR, "Failed to create config directory: %s", sb_config_dir.data);
        exit(EXIT_FAILURE);
    }
    config_path.type = PT_DIR;
}

static String_Builder config_file_path(void) {
    ensure_config_dir();
    return sb_from_path_with_file(config_path, sv_from_cstr("envwalk"));
}

// Creates an empty config file, but only if there is none: an existing file that
// cannot be read must be left alone, it still holds the allowlist.
static void create_config_if_missing(const char *path) {
    if (access(path, F_OK) == 0 || errno != ENOENT)
        return;
    nob_log(NOB_INFO, "Generating a new config file");
    const int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) {
        nob_log(NOB_ERROR, "Failed to create config file %s: %s", path, strerror(errno));
        exit(EXIT_FAILURE);
    }
    close(fd);
}

// Makes concurrent `allow` and `deny` wait for each other, from before the config is
// read until the process ends. The directory is locked because saving replaces the file.
void lock_config(void) {
    ensure_config_dir();
    Defer(String_Builder) dir = sb_from_path(config_path, true);
    const int fd = open(dir.data, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0 || flock(fd, LOCK_EX) != 0)
        nob_log(NOB_WARNING, "Could not lock %s: %s", dir.data, strerror(errno));
}

void parse_config() {
    Defer(String_Builder) sb_config_file = config_file_path();
    create_config_if_missing(sb_config_file.data);

    PathList *allowed_paths = &config.allowed_paths;
    Defer(String_Builder) sb = {0};
    if (!read_entire_file(sb_config_file.data, &sb))
        exit(EXIT_FAILURE);

    String_View sv = sb_to_sv(sb);
    while (sv.count > 0) {
        String_View line = sv_chop_by_delim(&sv, '\n');
        line = sv_trim(line);

        if ((line.count == 0) ||
            (line.count > 0 && line.data[0] == '#') ||
            (line.count > 1 && line.data[0] == '/' && line.data[1] == '/'))
            continue;

        const String_View key = sv_chop_by_delim(&line, '=');
        if (line.count == 0) {
            nob_log(NOB_WARNING, "Missing value for key: %.*s", (int) key.count, key.data);
            continue;
        }

        if (!sv_starts_with(key, sv_from_cstr("allowed"))) {
            nob_log(NOB_WARNING, "Unknown key: %.*s", (int) key.count, key.data);
            continue;
        }

        const Path path = path_from_sv(line);
        da_append(allowed_paths, path);
    }
}

static bool write_all(const int fd, const char *data, size_t count) {
    while (count > 0) {
        const ssize_t n = write(fd, data, count);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        data += n;
        count -= n;
    }
    return true;
}

// Writes a temporary file and renames it over `path`, so that a failure at any point
// leaves the previous contents intact.
static bool replace_file(const char *path, const char *data, const size_t count) {
    // If the config is a symlink (dotfiles), replace its target and not the link.
    Defer(char) *real = realpath(path, nullptr);
    if (real != nullptr)
        path = real;

    struct stat st;
    const mode_t mode = stat(path, &st) == 0 ? st.st_mode & 0777 : 0644;

    Defer(String_Builder) tmp = {0};
    sb_append_cstr(&tmp, path);
    sb_append_cstr(&tmp, ".XXXXXX");
    sb_append_null(&tmp);

    const int fd = mkstemp(tmp.data);
    if (fd < 0)
        return false;

    bool ok = write_all(fd, data, count) && fchmod(fd, mode) == 0 && fsync(fd) == 0;
    int err = errno;
    if (close(fd) != 0 && ok) {
        ok = false;
        err = errno;
    }
    if (ok && rename(tmp.data, path) != 0) {
        ok = false;
        err = errno;
    }
    if (!ok) {
        unlink(tmp.data);
        errno = err;
    }
    return ok;
}

void save_config() {
    Defer(String_Builder) sb_config_file = config_file_path();

    Defer(String_Builder) sb = {0};
    for (size_t i = 0; i < config.allowed_paths.count; ++i) {
        Defer(String_Builder) path_sb = sb_from_path(config.allowed_paths.items[i], false);
        sb_append_cstr(&sb, "allowed=");
        sb_append_buf(&sb, path_sb.data, path_sb.count);
        sb_append_cstr(&sb, "\n");
    }
    if (!replace_file(sb_config_file.data, sb.data, sb.count)) {
        nob_log(NOB_ERROR, "Failed to write config file %s: %s", sb_config_file.data, strerror(errno));
        exit(EXIT_FAILURE);
    }
}

bool is_path_allowed(const Path path) {
    if (get_path_type(path) != PT_DIR) {
        Defer(String_Builder) sb = sb_from_path(path, true);
        nob_log(NOB_WARNING, "\"%s\" must be a folder", sb.data);
        return false;
    }
    for (size_t i = 0; i < config.allowed_paths.count; ++i) {
        if (path_eq(config.allowed_paths.items[i], path)) {
            return true;
        }
    }
    return false;
}

// Does not take ownership of `path`; a copy is stored in the allowlist when the
// path is accepted. The caller remains responsible for freeing `path`.
int allow_path(Path path) {
    Defer(String_Builder) sb = sb_from_path(path, true);
    if (path.type != PT_DIR) {
        nob_log(NOB_ERROR, "%s must be a folder", sb.data);
        return 1;
    }

    if (strchr(sb.data, '\n') != nullptr) {
        // It would be read back as more than one config line.
        nob_log(NOB_ERROR, "A folder with a line break in its name cannot be allowed");
        return 1;
    }

    nob_log(NOB_INFO, "Adding %s to allowed paths", sb.data);

    if (!is_path_allowed(path)) {
        da_append(&config.allowed_paths, path_copy(path));
    }

    save_config();
    return 0;
}

// Does not take ownership of `path`; it is only compared. The caller remains
// responsible for freeing `path`.
int deny_path(Path path) {
    Defer(String_Builder) sb = sb_from_path(path, true);

    bool found = false;
    for (size_t i = 0; i < config.allowed_paths.count;) {
        if (path_eq(path, config.allowed_paths.items[i])) {
            Path_free(&config.allowed_paths.items[i]);
            da_remove_unordered(&config.allowed_paths, i);
            found = true; // keep going: a hand-edited config may repeat it
        } else {
            ++i;
        }
    }

    if (!found) {
        nob_log(NOB_WARNING, "%s is not in the allowed paths", sb.data);
        return 0;
    }

    nob_log(NOB_INFO, "Removing %s from allowed paths", sb.data);
    save_config();
    return 0;
}

int list_paths() {
    printf("List of paths to be autoloaded:\n");
    for (size_t i = 0; i < config.allowed_paths.count; ++i) {
        Defer(String_Builder) sb = sb_from_path(config.allowed_paths.items[i], true);
        printf("- %s\n", sb.data);
    }
    return 0;
}

void Config_free(void) {
    for (size_t i = 0; i < config.allowed_paths.count; ++i)
        Path_free(&config.allowed_paths.items[i]);
    da_free(config.allowed_paths);
    config = (Config){0};
    Path_free(&config_path);
}

#ifdef TESTING
void config_reset_for_testing(void) {
    Config_free();
}
#endif
