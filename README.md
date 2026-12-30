# Video controls for Gallery and Lautta (Sailfish OS)

Choose the **audio track** and the **subtitles** of a video, and set brightness and volume with gestures, in the video players of the stock **Gallery** and of [**Lautta**](https://github.com/muhnschein/lautta).

This package and [gst-extra-codecs](https://github.com/bigbob-fun/sailfishos-gst-extra-codecs) complete each other:

| Package | What it brings |
|---|---|
| **gst-extra-codecs** | the formats: AV1, E-AC3, DTS, TrueHD, 4K, Blu-ray and DVD subtitles |
| **sailfishos-video-controls** (this one) | the buttons: audio tracks, subtitles, gestures |

Tested only on the **Jolla Phone (2026)**, aarch64, **Sailfish OS 5.2.0.23**, with **Lautta 1.1.2**.

| Audio tracks | Subtitles |
|---|---|
| ![Audio tracks](screenshots/audio-tracks.jpeg) | ![Subtitles](screenshots/subtitles.jpeg) |
| **Brightness (left side)** | **Volume (right side)** |
| ![Brightness](screenshots/brightness.jpeg) | ![Volume](screenshots/volume.jpeg) |

<small>Film: *Elephants Dream*, © 2006 Blender Foundation / Netherlands Media Art Institute, CC-BY 2.5, www.elephantsdream.org</small>

## Install

1. Install [Patchmanager](https://openrepos.net/content/patchmanager/patchmanager) 3.x.
2. As root (`devel-su`), download the [release](https://github.com/bigbob-fun/sailfishos-video-controls/releases/latest) into a dedicated folder and install the two files from there:

   ```
   mkdir -p ~/bigbob-deployments && cd ~/bigbob-deployments && rm -f ./*.rpm
   curl -fsSL https://api.github.com/repos/bigbob-fun/sailfishos-video-controls/releases/latest | grep -oE '"browser_download_url": *"[^"]+\.rpm"' | cut -d '"' -f4 | while read -r u; do curl -JLO "$u"; done
   rpm -U ./gst-extra-codecs-*.rpm ./sailfishos-video-controls-*.rpm
   ```

   If gst-extra-codecs 1.1.0 is already installed, give only the second file.
3. **Settings → Patchmanager**: turn on **Gallery: audio tracks, subtitles and video gestures** and, if you use Lautta 1.1.2, **Lautta: audio tracks, subtitles and video gestures**.
4. **Restart the phone.** The subtitles need it.

To remove it: `devel-su rpm -e sailfishos-video-controls`, then restart the phone. The two patches are turned off and the system file is put back.

## How to use it

| Where | What it does |
|---|---|
| Speaker button (two audio tracks or more) | tap: next audio track; long press: list of the tracks |
| Speech bubble button (one subtitle track or more) | tap: next subtitles, then none; long press: list |
| Vertical drag on the left, controls hidden | brightness, put back when leaving the video |
| Vertical drag on the right, controls hidden | volume, 100 levels |
| Double tap on the left or on the right, controls hidden | 10 s back or forward |
| Top left | name, size and definition of the video |

Gallery only: the video goes on in the background while the sound plays in a car over Bluetooth, the car shows its name and its buttons work, and a video paused by a lost Bluetooth headset resumes when it is back.

The texts are in French when the phone is in French, in English otherwise.

## What it changes in the system

**One system file is replaced**: `/usr/lib64/gstreamer-1.0/libgstpulseaudio.so`, the GStreamer sound output (package `gstreamer1.0-plugins-good`).

- **Why:** with the original file, switching between audio tracks can stop playback ("Disconnected"). GStreamer reads the clock of a sound stream that does not exist yet.
- **What is different:** the same GStreamer 1.26.11 source, with the patch Jolla already applies and [seven more lines](rpm/0002-pulsesink-Don-t-report-a-dead-server-without-a-strea.patch). It is also [proposed to Jolla](https://github.com/sailfishos/gst-plugins-good/pull/17).
- **After a Sailfish OS update:** the update brings Jolla's file back. If it is still GStreamer 1.26.11, the package puts the corrected one in place again. If it is another version, Jolla's file stays.
- **The original is kept**, and comes back when the package is removed. `/usr/libexec/sailfishos-video-controls/sound-output.sh status` tells which one is in place.

The rest is added or patched in a reversible way:

- a QML module, `bigbob.fun.mediastreams`, which lists and switches the tracks;
- two Patchmanager patches, for Gallery and Lautta;
- `/var/lib/environment/nemo/61-video-controls.conf`, which turns the subtitles on in the players: Sailfish OS turns them off. It replaces the manual setting of [this topic](https://forum.sailfishos.org/t/37199).

## Tests

On the phone, with Jolla's own Qt Multimedia, a clip with AAC, E-AC3, DTS and TrueHD tracks, and the sound muted:

- **Jolla's sound output:** playback stopped with "Disconnected" in 2 runs out of 3, after 8 and 45 quick changes.
- **This package:** 120 quick changes and 70 slower ones, no stop.
- **A second stop, "Internal data stream error":** Jolla's AAC decoder can stop playback when the sound moves from an AAC track to a track in another format. The QML module now prevents it; the 120 and 70 changes above include it.

The buttons and gestures were tried by hand in Gallery and Lautta.

## Limits

- The Lautta patch is made for Lautta 1.1.2: an update of Lautta may need a new patch. Turn it off before updating.
- A Sailfish OS update may change the Gallery files: turn the patch off before updating, and on again after.
- On another phone, the brightness gesture may start from a wrong level: the sandbox of the Gallery hides the brightness curve, so the one of the Jolla Phone (2026) is used.

## Build

`./fetch-sources.sh`, then `./build.sh` in the build shell of the Sailfish OS SDK.

## Licence

My code is under the BSD 3-Clause licence, see [LICENSE](LICENSE). The sound output comes from GStreamer (LGPL). The context lines of the patches keep the licences of the original Gallery and Lautta files.

---

*(Written with help from Claude Code; tested and checked by me.)*
