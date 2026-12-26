#!/usr/bin/env bash
# Runs the hooks in real interactive shells. Usage: shell_test.sh <envwalk binary>
# Every case gets its own HOME, with the allowed folders a, b, a/sub and "s  p".
set -u
bin=$(realpath "$1")
root=$(mktemp -d)
root=$(realpath "$root")
trap 'rm -rf "$root"' EXIT
failed=0
total=0

setup() {
    H=$(mktemp -d "$root/home.XXXXXX")
    mkdir -p "$H/.config" "$H/a/sub" "$H/b" "$H/c" "$H/s  p"
    printf 'allowed=%s\n' "$H/a" "$H/a/sub" "$H/b" "$H/s  p" >"$H/.config/envwalk"
    echo 'VA=1' >"$H/a/.env"
    echo 'VB=1' >"$H/b/.env"
    echo 'VS=1' >"$H/s  p/.env"
    : >"$H/before"
}

# run <shell>: runs the commands from stdin, one line at a time as if typed, after ~/before
# and the hook. Lines printed with "out" are the result.
run() {
    { echo "out() { echo \"OUT:\$*\" >&3; }"; cat "$H/before"; echo "eval \"\$('${hook_bin:-$bin}' hook $1)\""; } >"$H/rc"
    cp "$H/rc" "$H/.zshrc"
    local cmd=(bash --noprofile --rcfile "$H/rc" -i)
    [ "$1" = zsh ] && cmd=(zsh -d -i)
    (cd "$H" && env -i HOME="$H" ZDOTDIR="$H" PATH="$PATH" TERM=dumb EDITOR=vi "${cmd[@]}" 3>"$H/out" >"$H/log" 2>&1)
    sed -n 's/^OUT://p' "$H/out"
}

check() { # check <name> <expected> <actual>
    total=$((total + 1))
    if [ "$2" != "$3" ]; then
        failed=$((failed + 1))
        printf '  FAIL [%s] %s\n    expected: %q\n    got:      %q\n' "$sh" "$1" "$2" "$3" >&2
    fi
}

for sh in bash zsh; do
    if ! command -v $sh >/dev/null; then
        echo "hooks in $sh: skipped, not installed"
        continue
    fi
    echo "hooks in $sh:"

    setup
    check "loads, switches and unloads" "1- -1 -" "$(run $sh <<'X' | tr '\n' ' ' | sed 's/ $//'
cd a
out "$VA-${VB-}"
cd ../b
out "${VA-}-$VB"
cd /
out "${VA-}-${VB-}"
X
)"

    setup
    check "cd && command sees the new folder" "-1" "$(run $sh <<'X'
cd a
true
cd ../b && out "${VA-}-${VB-}"
X
)"

    setup
    cat >"$H/a/.env" <<'X'
A=$(touch "$HOME/pwned")
B=`touch "$HOME/pwned"`
C=a$$b$HOME
D={"k":"v"}
E="it's; touch $HOME/pwned"
F;touch=1
X
    check "values are only text" '$(touch "$HOME/pwned")|`touch "$HOME/pwned"`|a$$b$HOME|{"k":"v"}|it'"'"'s; touch $HOME/pwned|clean' "$(run $sh <<'X'
cd a
out "$A|$B|$C|$D|$E|$([ -e "$HOME/pwned" ] || echo clean)"
X
)"

    setup
    printf 'EDITOR=x\nPATH=/nowhere\nNEW="l1\nl2"\n' >"$H/a/.env"
    check "previous values come back" "x vi,same,unset,unset" "$(run $sh <<'X' | tr '\n' ' ' | sed 's/ $//'
P=$PATH
cd a
[ "$NEW" = $'l1\nl2' ] && out "$EDITOR"
cd ..
out "$EDITOR,$([ "$PATH" = "$P" ] && echo same),${NEW-unset},${ENVWALK_STATE-unset}"
X
)"

    setup
    echo 'EDITOR=y' >"$H/b/.env"
    echo 'EDITOR=x' >"$H/a/.env"
    check "previous value survives a second folder" "y vi" "$(run $sh <<'X' | tr '\n' ' ' | sed 's/ $//'
cd a
cd ../b
out "$EDITOR"
cd ..
out "$EDITOR"
X
)"

    setup
    echo 'DB_PASSWORD=secret' >"$H/a/.env"
    echo 'DB=x' >"$H/b/.env"
    check "name that is a prefix of another" "-x" "$(run $sh <<'X'
cd a
cd ../b
out "${DB_PASSWORD-}-$DB"
X
)"

    setup
    printf 'A=~/new.log  # not created yet\nB=~1.2\nC=~bob/x\nD=~\nE="~/q r"\n' >"$H/a/.env"
    check "~ is only the home folder" "$H/new.log|~1.2|~bob/x|$H|$H/q r" "$(run $sh <<'X'
cd a
out "$A|$B|$C|$D|$E"
X
)"

    setup
    ln -s "$H/a" "$H/link"
    check "through a symlink" "1 unset" "$(run $sh <<'X' | tr '\n' ' ' | sed 's/ $//'
cd link
out "$VA"
cd /
out "${VA-unset}"
X
)"

    setup
    check "folder removed" "unset" "$(run $sh <<'X'
cd a
true
rm -r ../a
cd ..
out "${VA-unset}"
X
)"

    setup
    check "denied while inside" "unset" "$(hook_bin=$bin; run $sh <<X
cd a
true
'$bin' deny
out "\${VA-unset}"
X
)"

    setup
    check "variable removed from .env" "2 unset" "$(run $sh <<'X' | tr '\n' ' ' | sed 's/ $//'
cd a
true
echo VA=2 > .env
out "$VA"
echo VC=1 > .env
out "${VA-unset}"
X
)"

    setup
    check "name with two spaces" "1 unset" "$(run $sh <<'X' | tr '\n' ' ' | sed 's/ $//'
cd "s  p"
out "$VS"
cd /
out "${VS-unset}"
X
)"

    setup
    mkdir "$H/my to'ols"
    cp "$bin" "$H/my to'ols/envwalk"
    # shellcheck disable=SC2030
    check "installed in a path with a space and a quote" "1" "$(PATH="$H/my to'ols:$PATH"; hook_bin=envwalk; run $sh <<'X'
cd a
out "$VA"
X
)"

    setup
    echo 'export VA=child' >"$H/a/sub/.env"
    check "child folder wins, with export" "child 1" "$(run $sh <<'X' | tr '\n' ' ' | sed 's/ $//'
cd a/sub
out "$VA"
cd ..
out "$VA"
X
)"

    setup
    mkdir "$H/a/sub/.env"
    check "folder named .env" "1" "$(run $sh <<'X'
cd a/sub
out "$VA"
X
)"

    setup
    check "child shell in another folder" "unset vi" "$(echo 'EDITOR=x' >>"$H/a/.env"; run $sh <<X | tr '\n' ' ' | sed 's/ $//'
cd a
true
cd .. && out "\${VA-unset} \$EDITOR"
X
)"

    setup
    check "exit status is kept" "1 0" "$(run $sh <<'X' | tr '\n' ' ' | sed 's/ $//'
cd a
false
out $?
true
out $?
X
)"
done

sh=bash

# Any way PROMPT_COMMAND may have been set, before the hook.
for pc in 'PROMPT_COMMAND=mine' 'PROMPT_COMMAND="mine; "' 'PROMPT_COMMAND=(true mine)'; do
    setup
    printf '%s\n' 'mine() { local st=$?; [ -n "${log-}" ] && out "st=$st"; }' "$pc" >"$H/before"
    # The file changes while the prompt waits, so the next command must load it again.
    check "$pc" "st=0 st=1 now=2" "$({
        printf '%s\n' 'cd a' 'log=1' false 'log='
        sleep 0.7
        echo VA=2 >"$H/a/.env"
        echo 'out "now=$VA"'
    } | run bash | tr '\n' ' ' | sed 's/ $//')"
done

setup
cat >"$H/before" <<'X'
n=0
trap 'n=$((n + 1)); q='"'it'\\''s'"'' DEBUG
X
check "existing DEBUG trap is kept" "yes it's 1" "$(run bash <<'X'
cd a
before=$n
true
out "$([ $n -gt $before ] && echo yes) $q $VA"
X
)"

setup
check "loading .bashrc again adds nothing" "1 1 1" "$(run bash <<'X'
source ./rc
source ./rc
cd a
out "$(trap -p DEBUG | grep -o __envwalk_hook_preexec | wc -l) $(grep -o __envwalk_hook_precmd <<<"$PROMPT_COMMAND" | wc -l) $VA"
X
)"

echo "$((total - failed))/$total shell checks passed"
[ $failed -eq 0 ]
