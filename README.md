# envwalk

envwalk is a simple environment manager for your shell. It automatically loads `.env` files when you enter an allowed directory and unloads them when you leave.

## Features

- Automatically loads `.env` files from the current directory and its parents
- Restores the previous variables when you leave a directory
- Per-directory allowlist — only directories you explicitly allow are loaded
- `~` in values is expanded to `$HOME`
- Supports zsh and bash

## Installation

**Build from source:**

```sh
make
sudo cp envwalk /usr/local/bin/envwalk
```

**Arch Linux:**

```sh
make arch-install
```

**Ubuntu/Debian:**

```sh
make ubuntu
sudo dpkg -i ../envwalk_*.deb
```

**Fedora:**

```sh
make fedora-install
```

## Shell setup

Add to `~/.zshrc`:

```sh
eval "$(envwalk hook zsh)"
```

Add to `~/.bashrc`:

```sh
eval "$(envwalk hook bash)"
```

## Usage

| Command                | Description                                    |
| ---------------------- | ---------------------------------------------- |
| `envwalk allow [path]` | Allow a directory to auto-load its `.env` file |
| `envwalk deny [path]`  | Remove a directory from the allowed list       |
| `envwalk list`         | Show all allowed directories                   |
| `envwalk hook <shell>` | Print the shell hook (`zsh` or `bash`)         |
| `envwalk help`         | Show help                                      |

`allow` and `deny` default to the current directory when no path is given.

## .env file format

```sh
KEY=value
export OTHER=value         # "export" is optional
QUOTED="hello world"       # may span several lines; \" \\ \$ \` are unescaped
PATH_VAR=~/projects        # a leading ~ or ~/ is expanded to $HOME
# lines starting with # or // are ignored, and so is a # after a space
# duplicate keys are ignored (first wins)
```

Values are plain text. Nothing in them is run or expanded by the shell: `$VAR`, `$(command)` and backticks are kept as they are. This also means that `PATH=~/bin:$PATH` does not work.

Lines with an invalid variable name or unclosed quotes are reported and ignored.

## How it works

On every command, envwalk traverses from the current directory up to the root, loading `.env` files from all allowed directories it finds. The closest directory wins.

Variables that are no longer defined there, because you left the directory, denied it or edited its `.env`, get the value they had before envwalk set them, or are unset if they had none. The names and previous values are kept in the exported variable `ENVWALK_STATE`.

## Development

```sh
make               # debug build
make release       # optimized build
make test            # run tests (unit tests, and the hooks in real bash and zsh sessions)
make clean           # remove build artifacts
make arch            # build Arch Linux package
make arch-install    # build and install Arch Linux package
make ubuntu          # build Ubuntu/Debian package
make fedora          # build Fedora RPM package
make fedora-install  # build and install Fedora RPM package
make package         # build all three packages
```

### Releasing

Use the release script to bump the version. It updates `packaging/arch/PKGBUILD` (version and SHA256 checksums), `packaging/arch/CHANGELOG`, and `packaging/ubuntu/changelog`, then commits, tags, pushes, and creates a GitHub release.

> **Note:** the SHA256 checksums in `PKGBUILD` must be kept in sync with the source files. The release script handles this automatically — do not update them manually.
>
> **Before running `make arch`, `make arch-install`, or `make package` after modifying any source files**, run `scripts/release.sh --preview <type>` first to regenerate the SHA256 checksums in `packaging/arch/PKGBUILD`. Without this step, `makepkg` will reject the build due to checksum mismatch.

```sh
scripts/release.sh <major|minor|fix>   # bump version, commit, tag, push
scripts/release.sh --preview <type>    # apply changes locally without committing
scripts/release.sh --dry-run <type>    # preview diff and revert
```

Contributions are welcome!
