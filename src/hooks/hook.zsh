autoload -Uz add-zsh-hook

add-zsh-hook -d preexec envwalk_exec
add-zsh-hook -d chpwd envwalk_chpwd

envwalk_exec() {
    eval "$(%s)"
}
envwalk_chpwd() {
    envwalk_exec
}
add-zsh-hook chpwd envwalk_chpwd
add-zsh-hook preexec envwalk_exec
