#!/bin/sh
# Puts the corrected GStreamer sound output of this package in the place of the
# Sailfish OS one, or gives the original back.
# Usage: sound-output.sh enable|disable|status      (root, also run by the RPM)
SYSTEM=/usr/lib64/gstreamer-1.0/libgstpulseaudio.so
DIR=/usr/libexec/sailfishos-video-controls
NEW="$DIR/libgstpulseaudio.so"
ORIGINAL="$DIR/libgstpulseaudio.so.original"
STATE="$DIR/installed.md5"
VERSION=1.26.11

sum() { md5sum < "$1" | cut -d' ' -f1; }
ours() { [ -s "$STATE" ] && [ -f "$SYSTEM" ] && [ "$(sum "$SYSTEM")" = "$(cat "$STATE")" ]; }

put() { # file: copied next to the system one, checked, then renamed over it
    cp -p "$1" "$SYSTEM.new" && [ "$(sum "$1")" = "$(sum "$SYSTEM.new")" ] &&
        chown root:root "$SYSTEM.new" && chmod 755 "$SYSTEM.new" && mv -f "$SYSTEM.new" "$SYSTEM" && return 0
    rm -f "$SYSTEM.new"
    return 1
}

case "$1" in
enable)
    [ -f "$SYSTEM" ] && [ -f "$NEW" ] || exit 0
    # Anything that is not ours is the system file, possibly just updated
    if ! ours; then
        rm -f "$ORIGINAL" "$STATE"
        # Another GStreamer version: the system file stays
        if ! grep -aqF "$VERSION" "$SYSTEM"; then
            echo "sound output: this GStreamer is not $VERSION, system file kept"; exit 0
        fi
        cp -p "$SYSTEM" "$ORIGINAL.new" && [ "$(sum "$SYSTEM")" = "$(sum "$ORIGINAL.new")" ] &&
            mv -f "$ORIGINAL.new" "$ORIGINAL" || { rm -f "$ORIGINAL.new"; echo "sound output: no backup, nothing replaced" >&2; exit 0; }
    fi
    put "$NEW" && sum "$NEW" > "$STATE" || { echo "sound output: not replaced" >&2; exit 0; }
    ;;
disable)
    # If the system file came back by itself, it is left alone
    if ours && [ -f "$ORIGINAL" ]; then put "$ORIGINAL" || { echo "sound output: original not restored, package kept" >&2; exit 1; }; fi
    rm -f "$ORIGINAL" "$STATE"
    ;;
status)
    ours && echo "sound output: sailfishos-video-controls" || echo "sound output: Sailfish OS"
    ;;
*)
    echo "Usage: $0 enable|disable|status"; exit 1
    ;;
esac
exit 0
