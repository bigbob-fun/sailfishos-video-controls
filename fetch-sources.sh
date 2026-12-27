#!/bin/bash
# Downloads the upstream archive into rpm/ and checks it.
set -euo pipefail
cd "$(dirname "$0")/rpm"
f=gst-plugins-good-1.26.11.tar.xz
[ -f "${f}" ] || curl -fL --retry 3 -o "${f}" "https://gstreamer.freedesktop.org/src/gst-plugins-good/${f}"
sha256sum -c SHA256SUMS
