#define _POSIX_C_SOURCE 200809L

#include <string.h>
#include <unistd.h>

#include "dotenv.h"
#include "path.h"
#include "framework.h"

// Build a temp Path, parse the .env in it, and free it (parse_dotenv does not
// take ownership of the folder Path).
static bool parse_dir(Variables *vars, const char *dir)
{
    Defer(Path) p = path_from_cstr(dir);
    return parse_dotenv(vars, p);
}

static void test_dotenv_basic(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("KEY=value\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].key, "KEY");
    ASSERT_SV_EQ(vars.items[0].value, "value");
}

static void test_dotenv_quoted_value(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("KEY=\"hello world\"\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].value, "hello world");
}

static void test_dotenv_comments(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("# hash comment\n// slash comment\nKEY=value\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].key, "KEY");
}

static void test_dotenv_empty_lines(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("\nA=1\n\nB=2\n\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 2);
}

static void test_dotenv_multiple_keys(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("A=1\nB=2\nC=3\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 3);
    ASSERT_SV_EQ(vars.items[0].key, "A");
    ASSERT_SV_EQ(vars.items[1].key, "B");
    ASSERT_SV_EQ(vars.items[2].key, "C");
}

static void test_dotenv_duplicate_keeps_first(void)
{
    int saved = nob_minimal_log_level;
    nob_minimal_log_level = NOB_ERROR;
    Defer(char) *dir = write_temp_dotenv_dir("KEY=first\nKEY=second\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].value, "first");
    nob_minimal_log_level = saved;
}

static void test_dotenv_nonexistent_file(void)
{
    nob_set_log_handler(nob_null_log_handler);
    Defer(Variables) vars = {0};
    ASSERT(!parse_dir(&vars, "/tmp/envwalk_no_such_dir_xyz/"));
    ASSERT(vars.count == 0);
    nob_set_log_handler(nob_default_log_handler);
}

static void test_dotenv_existing_dir_without_env(void)
{
    // An existing directory with no .env is a no-op: parse_dotenv returns true
    // with zero vars (distinct from a nonexistent directory, which returns false).
    char dir[] = "/tmp/envwalk_noenv_XXXXXX";
    mkdtemp(dir);
    char dir_slash[4096];
    snprintf(dir_slash, sizeof(dir_slash), "%s/", dir);
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir_slash));
    ASSERT(vars.count == 0);
    rmdir(dir);
}

static void test_dotenv_tilde_value_preserved(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("MYPATH=~/projects\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].value, "~/projects");
}

static void test_dotenv_empty_file(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 0);
}

static void test_dotenv_no_trailing_newline(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("KEY=value");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].key, "KEY");
    ASSERT_SV_EQ(vars.items[0].value, "value");
}

static void test_dotenv_value_contains_equals(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("KEY=foo=bar=baz\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].key, "KEY");
    ASSERT_SV_EQ(vars.items[0].value, "foo=bar=baz");
}

static void test_dotenv_path_recorded(void)
{
    Defer(char) *dir = write_temp_dotenv_dir("KEY=value\n");
    char dotenv_path[4096];
    snprintf(dotenv_path, sizeof(dotenv_path), "%s.env", dir);
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].path, dotenv_path);
}

// Parses `content` without logging and compares the result with "KEY=value" strings.
static void check_dotenv(const char *content, const size_t count, const char *const *expected)
{
    Defer(char) *dir = write_temp_dotenv_dir(content);
    Defer(Variables) vars = {0};
    nob_set_log_handler(nob_null_log_handler);
    ASSERT(parse_dir(&vars, dir));
    nob_set_log_handler(nob_default_log_handler);
    ASSERT(vars.count == count);
    for (size_t i = 0; i < count && i < vars.count; ++i)
    {
        Defer(String_Builder) sb = {0};
        sb_append_buf(&sb, vars.items[i].key.data, vars.items[i].key.count);
        sb_append(&sb, '=');
        sb_append_buf(&sb, vars.items[i].value.data, vars.items[i].value.count);
        sb_append_null(&sb);
        ASSERT_STR_EQ(sb.items, expected[i]);
    }
}
#define CHECK_DOTENV(content, ...)                                       \
    do                                                                   \
    {                                                                    \
        const char *const expected[] = {__VA_ARGS__};                    \
        check_dotenv(content, sizeof(expected) / sizeof(*expected), expected); \
    } while (0)

static void test_dotenv_invalid_keys_skipped(void)
{
    CHECK_DOTENV("=v\n1A=v\nA-B=v\nA B=v\nA;id=v\nENVWALK_STATE=v\nOK_1=v\n", "OK_1=v");
}

static void test_dotenv_spaces_around_equals(void)
{
    CHECK_DOTENV("A = 1\nB= \"2 \" \n", "A=1", "B=2 ");
}

static void test_dotenv_trailing_comments(void)
{
    CHECK_DOTENV("A=~/p    # c\nB=\"x # y\" # c\nC=a#b\nD=#f\nE=http://h/#x\nF=   # only\nG= 'a # b' # c\n"
                 "H=\"x\"# c\n",
                 "A=~/p", "B=x # y", "C=a#b", "D=#f", "E=http://h/#x", "G='a # b'", "H=x");
}

static void test_dotenv_multiline_value(void)
{
    CHECK_DOTENV("PEM=\"-----BEGIN\nabc/d==\n-----END\"\nA=1\n", "PEM=-----BEGIN\nabc/d==\n-----END", "A=1");
}

static void test_dotenv_escapes_in_quotes(void)
{
    CHECK_DOTENV("A=\"{\\\"a\\\":1}\"\nB=\"a\\\\\"\nC=\"a\\nb\"\nD=a\\b\nE={\"a\":\"b\"}\n",
                 "A={\"a\":1}", "B=a\\", "C=a\\nb", "D=a\\b", "E={\"a\":\"b\"}");
}

static void test_dotenv_bad_quotes_skip_only_that_line(void)
{
    CHECK_DOTENV("A=\"open\nB=1\n", "B=1");
    CHECK_DOTENV("A=\"open\nB=\"x\"\nC=2\n", "B=x", "C=2");
    CHECK_DOTENV("A=\"x\"y\nB=1\n", "B=1");
}

static void test_dotenv_empty_quotes(void)
{
    CHECK_DOTENV("A=\"\"\nB=1\n", "A=", "B=1");
}

static void test_dotenv_windows_line_ends(void)
{
    CHECK_DOTENV("A=1\r\nB=\"2\"\r\n", "A=1", "B=2");
}

static void test_dotenv_folder_named_env(void)
{
    char dir[] = "/tmp/envwalk_venv_XXXXXX";
    mkdtemp(dir);
    char env[4096];
    snprintf(env, sizeof(env), "%s/.env", dir);
    mkdir(env, 0755);
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 0);
    rmdir(env);
    rmdir(dir);
}

static void test_dotenv_missing_value_skipped(void)
{
    int saved = nob_minimal_log_level;
    nob_minimal_log_level = NOB_ERROR;
    Defer(char) *dir = write_temp_dotenv_dir("KEYONLY\nA=1\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].key, "A");
    nob_minimal_log_level = saved;
}

static void test_dotenv_single_quoted_value_not_stripped(void)
{
    // Only double quotes are stripped; single quotes remain in value
    Defer(char) *dir = write_temp_dotenv_dir("KEY='hello world'\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].value, "'hello world'");
}

static void test_dotenv_export_prefix_stripped(void)
{
    CHECK_DOTENV("export A=1\nexport\t B=2\nexport=3\nexported=4\nA=5\n", "A=1", "B=2", "export=3", "exported=4");
}

static void test_dotenv_whitespace_trimmed_from_line(void)
{
    // sv_trim strips leading/trailing whitespace from the whole line
    Defer(char) *dir = write_temp_dotenv_dir("  KEY=value   \n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].key, "KEY");
    ASSERT_SV_EQ(vars.items[0].value, "value");
}

static void test_dotenv_key_equals_empty_value_skipped(void)
{
    // "KEY=" has equals but empty value — treated same as missing value, skipped
    int saved = nob_minimal_log_level;
    nob_minimal_log_level = NOB_ERROR;
    Defer(char) *dir = write_temp_dotenv_dir("KEY=\nA=1\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].key, "A");
    nob_minimal_log_level = saved;
}

static void test_dotenv_whitespace_only_line_skipped(void)
{
    // Line containing only spaces is trimmed to empty and skipped
    Defer(char) *dir = write_temp_dotenv_dir("   \nA=1\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir));
    ASSERT(vars.count == 1);
    ASSERT_SV_EQ(vars.items[0].key, "A");
}

static void test_dotenv_accumulates_across_calls(void)
{
    // Two parse_dotenv calls into the same Variables accumulate entries
    Defer(char) *dir1 = write_temp_dotenv_dir("A=1\n");
    Defer(char) *dir2 = write_temp_dotenv_dir("B=2\n");
    Defer(Variables) vars = {0};
    ASSERT(parse_dir(&vars, dir1));
    ASSERT(parse_dir(&vars, dir2));
    ASSERT(vars.count == 2);
    ASSERT_SV_EQ(vars.items[0].key, "A");
    ASSERT_SV_EQ(vars.items[1].key, "B");
}

void run_dotenv_tests(void)
{
    printf("dotenv:\n");
    SUITE("basic key=value");
    test_dotenv_basic();
    SUITE("quoted value");
    test_dotenv_quoted_value();
    SUITE("comments");
    test_dotenv_comments();
    SUITE("empty lines");
    test_dotenv_empty_lines();
    SUITE("multiple keys");
    test_dotenv_multiple_keys();
    SUITE("duplicate keeps first");
    test_dotenv_duplicate_keeps_first();
    SUITE("nonexistent file");
    test_dotenv_nonexistent_file();
    SUITE("existing dir without .env");
    test_dotenv_existing_dir_without_env();
    SUITE("tilde value preserved");
    test_dotenv_tilde_value_preserved();
    SUITE("empty file");
    test_dotenv_empty_file();
    SUITE("no trailing newline");
    test_dotenv_no_trailing_newline();
    SUITE("value contains =");
    test_dotenv_value_contains_equals();
    SUITE("path recorded");
    test_dotenv_path_recorded();
    SUITE("invalid keys skipped");
    test_dotenv_invalid_keys_skipped();
    SUITE("spaces around =");
    test_dotenv_spaces_around_equals();
    SUITE("trailing comments");
    test_dotenv_trailing_comments();
    SUITE("multi-line value");
    test_dotenv_multiline_value();
    SUITE("escapes in quotes");
    test_dotenv_escapes_in_quotes();
    SUITE("bad quotes skip only that line");
    test_dotenv_bad_quotes_skip_only_that_line();
    SUITE("empty quotes");
    test_dotenv_empty_quotes();
    SUITE("windows line ends");
    test_dotenv_windows_line_ends();
    SUITE("folder named .env");
    test_dotenv_folder_named_env();
    SUITE("missing value skipped");
    test_dotenv_missing_value_skipped();
    SUITE("single-quoted value not stripped");
    test_dotenv_single_quoted_value_not_stripped();
    SUITE("export prefix stripped");
    test_dotenv_export_prefix_stripped();
    SUITE("whitespace trimmed from line");
    test_dotenv_whitespace_trimmed_from_line();
    SUITE("key= empty value skipped");
    test_dotenv_key_equals_empty_value_skipped();
    SUITE("whitespace-only line skipped");
    test_dotenv_whitespace_only_line_skipped();
    SUITE("accumulates across calls");
    test_dotenv_accumulates_across_calls();
}
