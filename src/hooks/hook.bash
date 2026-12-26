# Set once the variables are loaded for the current command line, cleared at the prompt.
__envwalk_preexec_running=0
ENVWALK_PREV_PWD="$PWD"

_envwalk_load() {
    ENVWALK_PREV_PWD="$PWD"
    eval "$(%s)"
}

# Runs before each simple command. Beyond the first one, only a change of directory
# matters, so that "cd project && command" sees the variables of the project.
__envwalk_hook_preexec() {
    local __envwalk_status=$?
    if [[ $__envwalk_preexec_running -eq 0 || "$PWD" != "$ENVWALK_PREV_PWD" ]]; then
        __envwalk_preexec_running=1
        _envwalk_load
    fi
    return $__envwalk_status
}

# Must be the last in PROMPT_COMMAND: whatever ran after it would be taken as the next
# command line.
__envwalk_hook_precmd() {
    local __envwalk_status=$?
    if [[ "$PWD" != "$ENVWALK_PREV_PWD" ]]; then
        _envwalk_load
    fi
    __envwalk_preexec_running=0
    return $__envwalk_status
}

# Keep what is already installed. Nothing is added twice if .bashrc is loaded again.
__envwalk_trap="$(trap -p DEBUG)"
if [[ "$__envwalk_trap" != *__envwalk_hook_preexec* ]]; then
    # It is printed as: trap -- 'quoted command' DEBUG
    __envwalk_trap="${__envwalk_trap#trap -- }"
    eval "__envwalk_trap=${__envwalk_trap%% DEBUG}"
    trap -- "__envwalk_hook_preexec; ${__envwalk_trap:-true}" DEBUG
fi
unset __envwalk_trap

if [[ "$(declare -p PROMPT_COMMAND 2>/dev/null)" == "declare -a"* ]]; then
    if [[ " ${PROMPT_COMMAND[*]} " != *" __envwalk_hook_precmd "* ]]; then
        PROMPT_COMMAND+=(__envwalk_hook_precmd)
    fi
elif [[ "${PROMPT_COMMAND:-}" != *__envwalk_hook_precmd* ]]; then
    PROMPT_COMMAND="${PROMPT_COMMAND:+$PROMPT_COMMAND$'\n'}__envwalk_hook_precmd"
fi
