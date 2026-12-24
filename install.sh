#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the app and install it for the current user, or remove it. Without an option nothing is written outside of the home folder.
# The part that deletes old packages and logs runs as root, so it is installed apart, where only root may write. Only that uses sudo.
# usage: install.sh [--remove | --engine | --remove-engine]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); build=$here/build
prefix=$HOME/.local; data=${XDG_DATA_HOME:-$prefix/share}; id=io.github.jvwaldrich0.VitroCleaner
desktop=$data/applications/$id.desktop; icon=$data/icons/hicolor/scalable/apps/$id.svg
bus=$data/dbus-1/services; unit=$data/systemd/user/vitro-cleaner.service
engine=/usr/local/libexec/vitro-cleaner; policy=/usr/local/share/polkit-1/actions/$id.policy

refresh() { # the menu and the icons, where these tools exist
    { update-desktop-database -q "$data/applications" || true; kbuildsycoca6 || true; } > /dev/null 2>&1
    if [[ -f $data/icons/hicolor/icon-theme.cache ]]; then gtk-update-icon-cache -qtf "$data/icons/hicolor" 2> /dev/null || true; fi
}
compile() { # targets
    cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" > /dev/null
    cmake --build "$build" -j"${JOBS:-$(nproc)}" --target "$@" > /dev/null
}

case ${1:-} in
--remove)
    systemctl --user disable --now vitro-cleaner.service 2> /dev/null || true
    rm -f "$prefix/bin/vitro-cleaner" "$prefix/bin/vitro-cleanerd" "$desktop" "$icon" "$bus/$id.service" "$bus/$id.Window.service" "$unit"
    systemctl --user daemon-reload 2> /dev/null || true
    refresh
    echo "Removed."
    if [[ -e $engine ]]; then echo "The part that runs as root is still there: ./install.sh --remove-engine"; fi
    exit ;;
--engine)
    compile vitro-cleaner-engine
    watched=1; [[ -d ${policy%/*} ]] || watched=0 # polkit only looks at folders that existed when it started
    sudo install -D -o root -g root -m755 "$build/vitro-cleaner-engine" "$engine/vitro-cleaner-engine"
    sudo install -D -o root -g root -m644 "$build/$id.policy" "$policy"
    echo "Installed. Vitro Cleaner can delete old packages and logs now, and asks for your password each time."
    if [[ $watched == 0 ]]; then echo "Until the computer starts again, the password prompt shows a generic text. It works the same."; fi
    exit ;;
--remove-engine)
    sudo rm -f "$engine/vitro-cleaner-engine" "$policy"
    if [[ -d $engine ]]; then sudo rmdir "$engine"; fi
    echo "Removed."
    exit ;;
"") ;;
*)
    echo "usage: install.sh [--remove | --engine | --remove-engine]" >&2
    exit 2 ;;
esac

compile vitro-cleaner vitro-cleanerd
# install replaces the file instead of writing into it, so an open window goes on
install -Dm755 -t "$prefix/bin" "$build/vitro-cleaner" "$build/vitro-cleanerd"
install -Dm644 "$build/$id.desktop" "$desktop"
install -Dm644 -t "$bus" "$build/$id.service" "$build/$id.Window.service"
install -Dm644 "$build/vitro-cleaner.service" "$unit"
install -Dm644 "$here/data/icon.svg" "$icon"
refresh
if systemctl --user daemon-reload 2> /dev/null; then
    systemctl --user enable -q vitro-cleaner.service
    systemctl --user restart vitro-cleaner.service
fi # without systemd it is the bus that starts it
echo "Installed. It is in the applications menu as Vitro Cleaner."
if [[ ! -e $engine/vitro-cleaner-engine ]]; then echo "To clean old packages and logs too: ./install.sh --engine (it asks for your password)"; fi
