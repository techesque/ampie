#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 James Rudge
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds and installs ampie, or removes it again. See --help.
set -euo pipefail

usage() {
    cat <<'END'
Usage: ./install.sh [options]

Builds ampie and installs it for the current user, in ~/.local. If something it
needs is missing, the system's package manager is asked to install it.

  --system      install for all users, in /usr/local (asks for your password)
  --prefix DIR  install in another folder
  --no-deps     do not install missing packages, only list them
  --yes         do not let the package manager ask for confirmation
  --uninstall   remove ampie from the same place; your presets are kept
  --help        show this message

Every change is recorded in share/ampie/INSTALL.LOG in the folder that ampie is
installed in: ~/.local/share/ampie/INSTALL.LOG, unless you choose another one.
END
}

say() { printf '%s\n' "$*"; }
die() { printf 'install.sh: %s\n' "$*" >&2; exit 1; }

command_line=$(printf '%q ' "$0" "$@")
prefix=${HOME:?}/.local
install_deps=true
assume_yes=false
uninstall=false

while [ $# -gt 0 ]; do
    case $1 in
        --system) prefix=/usr/local ;;
        --prefix)
            [ $# -ge 2 ] && [ -n "$2" ] || die "--prefix needs a folder"
            prefix=$(realpath -m -- "$2")
            shift ;;
        --no-deps) install_deps=false ;;
        --yes) assume_yes=true ;;
        --uninstall) uninstall=true ;;
        -h | --help) usage; exit 0 ;;
        *) usage >&2; die "unknown option $1" ;;
    esac
    shift
done

as_root() {
    if [ "$(id -u)" -eq 0 ]; then
        "$@"
    elif command -v sudo >/dev/null; then
        sudo "$@"
    else
        die "sudo is not installed. Run this as root instead: $*"
    fi
}

# Whether the prefix, or the nearest folder above it that exists, is ours to change.
prefix_is_writable() {
    local folder=$prefix
    while [ ! -e "$folder" ]; do folder=$(dirname -- "$folder"); done
    [ -w "$folder" ] && { [ ! -e "$prefix/bin" ] || [ -w "$prefix/bin" ]; }
}

in_prefix() {
    if prefix_is_writable; then "$@"; else as_root "$@"; fi
}

# Which package manager there is.
distro=unknown
if [ -r /etc/os-release ]; then
    # shellcheck disable=SC1091
    ids=$(. /etc/os-release && printf '%s %s' "${ID:-}" "${ID_LIKE:-}")
    for id in $ids; do
        case $id in
            debian | ubuntu) distro=debian ;;
            fedora) distro=fedora ;;
            arch) distro=arch ;;
            *) continue ;;
        esac
        break
    done
fi

# --- The log ---

log=$prefix/share/ampie/INSTALL.LOG
work=$(mktemp -d)
action=Install
result=FAILED
logging=false  # set once something is about to change
package_command=
new_folders=()

list_packages() {
    case $distro in
        debian) dpkg-query -W -f '${db:Status-Abbrev} ${Package}:${Architecture} ${Version}\n' | sed -n 's/^ii *//p' ;;
        fedora) rpm -qa --qf '%{NAME}.%{ARCH} %{VERSION}-%{RELEASE}\n' ;;
        arch) pacman -Q ;;
    esac | LC_ALL=C sort
}

# section TITLE, with the lines on standard input
section() {
    local lines
    lines=$(sed 's/^/  /')
    printf '\n%s:\n%s\n' "$1" "${lines:-  none}"
}

write_entry() {
    printf '%.0s=' {1..78}
    printf '\n%s %s: %s\n' "$action" "$(date '+%Y-%m-%d %H:%M:%S %z')" "$result"
    printf '%.0s=' {1..78}
    printf '\n'
    printf '%-10s%s\n' "Command:" "$command_line" "Run in:" "$start_folder" "User:" "$(id -un)" \
        "Prefix:" "$prefix" "Source:" "$source_version"

    if [ "$action" = Uninstall ]; then
        section "Files removed" <"$work/removed"
        printf '\nPackages, folders, presets and this log were left in place.\n\n'
        return
    fi

    if [ -n "$package_command" ]; then
        printf '%s\n' "$package_command" | section "Package manager"
        list_packages >"$work/after" || true
        # Everything that changed, including what the packages themselves needed.
        # A package can be there in several versions, such as a kernel on Fedora.
        awk 'NR == FNR { before[$1]; next } !($1 in before)' "$work/before" "$work/after" |
            section "Packages installed"
        awk 'NR == FNR { before[$1] = $2; seen[$0]; next }
             $1 in before && !($0 in seen) { print $1, before[$1], "->", $2 }' "$work/before" "$work/after" |
            section "Packages changed to another version"
        awk 'NR == FNR { after[$1]; next } !($1 in after)' "$work/after" "$work/before" |
            section "Packages removed"
    else
        section "Packages installed" </dev/null
    fi
    for folder in "${new_folders[@]}"; do
        if [ -d "$folder" ]; then printf '%s\n' "$folder"; fi
    done | LC_ALL=C sort -u | section "Folders created"
    section "Files installed" <"$work/added"
    section "Files replaced" <"$work/replaced"
    printf '\n'
}

say_how_to_start() {
    say
    say "ampie is installed in $prefix. Start it from the applications menu, or with:"
    local command=ampie
    case :$PATH: in
        *":$prefix/bin:"*) ;;
        *) command=$(printf '%q' "$prefix/bin/ampie") ;;
    esac
    if command -v pw-jack >/dev/null; then command="pw-jack $command"; fi
    say "  $command"
    say "It starts muted. Turn your speakers down before you unmute."
}

finish() {
    local status=$?
    trap - EXIT
    if $logging; then
        local folder
        folder=$(dirname -- "$log")
        while [ ! -e "$folder" ]; do
            new_folders+=("$folder")
            folder=$(dirname -- "$folder")
        done
        in_prefix mkdir -p -- "$(dirname -- "$log")" || true
        write_entry >"$work/entry" || true
        if in_prefix tee -a -- "$log" <"$work/entry" >/dev/null; then
            if [ "$action $result" = "Install done" ]; then
                say
                cat "$work/entry"
            fi
            say "This record was added to: $log"
        else
            printf 'install.sh: cannot write %s. The record of this run is:\n' "$log" >&2
            cat "$work/entry" >&2
        fi
    fi
    if [ "$action $result" = "Install done" ]; then say_how_to_start; fi
    rm -rf -- "$work"
    exit $status
}
: >"$work/added"
: >"$work/replaced"
: >"$work/removed"
trap finish EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

start_folder=$PWD
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
source_version="ampie $(sed -n "s/^  version: '\(.*\)',$/\1/p" meson.build)"
if commit=$(git rev-parse --short HEAD 2>/dev/null); then
    source_version+=", commit $commit"
    [ -z "$(git status --porcelain 2>/dev/null)" ] || source_version+=" with local changes"
fi

if $uninstall; then
    found=()
    for file in bin/ampie bin/ampie-live bin/ampie-render \
        share/applications/org.ampie.Ampie.desktop \
        share/icons/hicolor/scalable/apps/org.ampie.Ampie.svg \
        share/man/man1/ampie.1 share/man/man1/ampie-live.1 share/man/man1/ampie-render.1; do
        if [ -e "$prefix/$file" ]; then found+=("$prefix/$file"); fi
    done
    [ ${#found[@]} -gt 0 ] || die "ampie is not installed in $prefix"
    action=Uninstall
    logging=true
    in_prefix rm -f -- "${found[@]}"
    printf '%s\n' "${found[@]}" >"$work/removed"
    result=done
    say "Removed ampie from $prefix."
    say "Any presets and settings of yours are still in ${XDG_CONFIG_HOME:-$HOME/.config}/ampie."
    exit 0
fi

# --- What is missing ---

missing=()   # for people
packages=()  # for the package manager

# need DESCRIPTION DEBIAN-PACKAGE FEDORA-PACKAGE ARCH-PACKAGE
need() {
    missing+=("$1")
    case $distro in
        debian) packages+=("$2") ;;
        fedora) packages+=("$3") ;;
        arch) packages+=("$4") ;;
    esac
}

has_library() { command -v pkg-config >/dev/null && pkg-config --exists "$1"; }

find_missing() {
    missing=()
    packages=()
    command -v c++ >/dev/null || need "a C++ compiler" g++ gcc-c++ gcc
    command -v pkg-config >/dev/null || need "pkg-config" pkg-config pkgconf-pkg-config pkgconf
    command -v meson >/dev/null || need "Meson" meson meson meson
    has_library gtkmm-4.0 || need "gtkmm 4" libgtkmm-4.0-dev gtkmm4.0-devel gtkmm-4.0
    has_library sndfile || need "libsndfile" libsndfile1-dev libsndfile-devel libsndfile
    has_library nlohmann_json || need "nlohmann/json" nlohmann-json3-dev json-devel nlohmann-json
    has_library jack ||
        need "a JACK library" libjack-jackd2-dev pipewire-jack-audio-connection-kit-devel pipewire-jack
    # Only useful with PipeWire. Its absence does not stop the build.
    if command -v pipewire >/dev/null && ! command -v pw-jack >/dev/null; then
        need "pw-jack" pipewire-jack pipewire-jack-audio-connection-kit pipewire-jack
    fi
}

find_missing
if [ ${#missing[@]} -gt 0 ]; then
    say "Missing:"
    printf '  %s\n' "${missing[@]}"
    [ "$distro" != unknown ] ||
        die "this system's packages are not known to this script. Install the above, as described in README.md."
    if ! $install_deps; then
        die "install these packages first: ${packages[*]}"
    fi
    list_packages >"$work/before"
    logging=true
    yes=()
    case $distro in
        debian)
            if $assume_yes; then yes=(-y); fi
            package_command="apt-get update; apt-get install ${yes[*]} ${packages[*]}"
            as_root apt-get update
            as_root apt-get install "${yes[@]}" "${packages[@]}" ;;
        fedora)
            if $assume_yes; then yes=(-y); fi
            package_command="dnf install ${yes[*]} ${packages[*]}"
            as_root dnf install "${yes[@]}" "${packages[@]}" ;;
        arch)
            if $assume_yes; then yes=(--noconfirm); fi
            package_command="pacman -S --needed ${yes[*]} ${packages[*]}"
            as_root pacman -S --needed "${yes[@]}" "${packages[@]}" ;;
    esac
    hash -r
    find_missing
    [ ${#missing[@]} -eq 0 ] || die "still missing: ${missing[*]}"
fi

pkg-config --atleast-version=4.14 gtkmm-4.0 ||
    die "gtkmm $(pkg-config --modversion gtkmm-4.0) is too old. ampie needs 4.14 or later, so a newer release of your system."

# --- Build and install ---

# Not "build", which may be set up for development.
build=build-install
if [ -f $build/build.ninja ]; then
    meson setup --reconfigure $build --prefix "$prefix"
else
    meson setup $build --prefix "$prefix" --buildtype release
fi
meson compile -C $build

# What is there already, to tell new files and folders from old ones.
meson introspect --installed $build | python3 -c '
import json, sys
print("\n".join(sorted(json.load(sys.stdin).values())))' >"$work/files"
while IFS= read -r file; do
    if [ -e "$file" ]; then printf '%s\n' "$file"; fi
done <"$work/files" >"$work/old"
while IFS= read -r folder; do
    if [ ! -e "$folder" ]; then new_folders+=("$folder"); fi
done < <({ cat "$work/files"; printf '%s\n' "$log"; } | while IFS= read -r path; do
    while path=$(dirname -- "$path"); [ "$path" != / ]; do printf '%s\n' "$path"; done
done | LC_ALL=C sort -u)

logging=true
installed=true
in_prefix "$(command -v meson)" install -C $build --no-rebuild || installed=false
while IFS= read -r file; do
    if grep -qxF -- "$file" "$work/old"; then
        printf '%s\n' "$file" >>"$work/replaced"
    elif [ -e "$file" ]; then
        printf '%s\n' "$file" >>"$work/added"
    fi
done <"$work/files"
$installed || die "the installation failed"
result=done
