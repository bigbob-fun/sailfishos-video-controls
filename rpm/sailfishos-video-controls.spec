%global gst_version 1.26.11
%global debug_package %{nil}
%global patches %{_datadir}/patchmanager/patches

Name:       sailfishos-video-controls
Summary:    Audio tracks, subtitles and gestures for the video players of Gallery and Lautta
Version:    1.0.0
Release:    1.bigbob.fun
License:    BSD-3-Clause AND LGPL-2.1-or-later
URL:        https://github.com/bigbob-fun/sailfishos-video-controls
Source0:    https://gstreamer.freedesktop.org/src/gst-plugins-good/gst-plugins-good-%{gst_version}.tar.xz
Source1:    sound-output.sh
Source2:    61-video-controls.conf
# Patch of Sailfish OS, kept
Patch0:     0001-Set-specific-media.role-for-pulsesink-probe.patch
# The correction
Patch1:     0002-pulsesink-Don-t-report-a-dead-server-without-a-strea.patch
BuildRequires: pkgconfig(Qt5Qml)
BuildRequires: pkgconfig(Qt5DBus)
BuildRequires: pkgconfig(Qt5Multimedia)
BuildRequires: qt5-qtmultimedia-devel
BuildRequires: pkgconfig(gstreamer-1.0)
BuildRequires: pkgconfig(gstreamer-audio-1.0)
BuildRequires: pkgconfig(gstreamer-pbutils-1.0)
BuildRequires: pkgconfig(libpulse)
Requires:   qt5-qtmultimedia-gsttools
Requires:   gstreamer1.0-plugins-good
Requires:   patchmanager >= 3.0
Requires:   systemd
Provides:   qml-bigbob-fun-mediastreams = 1.1.0
Obsoletes:  qml-bigbob-fun-mediastreams < 1.1.0

%description
For the video players of Gallery and Lautta:
- audio track and subtitle buttons, gestures for brightness, volume and 10 s
  jumps: a QML module and two Patchmanager patches, to be turned on in
  Settings > Patchmanager
- subtitles shown at all: one setting, read when the phone starts
- a corrected GStreamer sound output: switching between audio tracks could stop
  playback. It takes the place of one system file, libgstpulseaudio.so; removing
  the package puts the original back.

%prep
%setup -q -c -T -a 0
cd gst-plugins-good-%{gst_version}
patch -p3 < %{PATCH0}
patch -p3 < %{PATCH1}
cd ..
cp -r %{_sourcedir}/../module %{_sourcedir}/../patches %{_sourcedir}/../LICENSE .

%build
top="$PWD"
cd module
%qmake5
%make_build
cd "$top"
src=gst-plugins-good-%{gst_version}/ext/pulse
gst="gstreamer-1.0 gstreamer-base-1.0 gstreamer-audio-1.0 gstreamer-pbutils-1.0 libpulse"
gcc -shared -fPIC -O2 -Wall -DGETTEXT_PACKAGE='"gst-plugins-good-1.0"' \
    -DVERSION='"%{gst_version}"' -DPACKAGE='"gst-plugins-good"' -DGST_LICENSE='"LGPL"' \
    -DPACKAGE_VERSION='"%{gst_version}"' \
    -DGST_PACKAGE_NAME='"%{name} for Sailfish OS"' -DGST_PACKAGE_ORIGIN='"%{url}"' \
    -DHAVE_UNISTD_H -I$src -I${src%/ext/pulse}/gst-libs $(pkg-config --cflags $gst) $src/*.c -o libgstpulseaudio.so \
    -Wl,-z,defs -Wl,--as-needed $(pkg-config --libs $gst) -lm

%install
cd module
%qmake5_install
cd ..
strip -g %{buildroot}%{_libdir}/qt5/qml/bigbob/fun/mediastreams/*.so
for p in patches/*; do
    install -d %{buildroot}%{patches}/${p##*/}
    install -m 644 $p/patch.json $p/unified_diff.patch %{buildroot}%{patches}/${p##*/}/
done
install -D -m 755 libgstpulseaudio.so %{buildroot}%{_libexecdir}/%{name}/libgstpulseaudio.so
strip -g %{buildroot}%{_libexecdir}/%{name}/libgstpulseaudio.so
install -m 755 %{SOURCE1} %{buildroot}%{_libexecdir}/%{name}/
install -D -m 644 %{SOURCE2} %{buildroot}/var/lib/environment/nemo/61-video-controls.conf
lic=%{buildroot}%{_datadir}/licenses/%{name}
install -D -m 644 LICENSE $lic/LICENSE
install -m 644 gst-plugins-good-%{gst_version}/COPYING $lic/COPYING.gst-plugins-good

%post
%{_libexecdir}/%{name}/sound-output.sh enable

# An update of the system package brings its file back: take its place again,
# only if it is still the same GStreamer version
%triggerin -- gstreamer1.0-plugins-good
%{_libexecdir}/%{name}/sound-output.sh enable

%preun
if [ "$1" -eq 0 ]; then
    for p in bigbob.fun-gallery-subtitles bigbob.fun-lautta-video-controls; do
        busctl --system --timeout=30 call org.SfietKonstantin.patchmanager \
            /org/SfietKonstantin/patchmanager org.SfietKonstantin.patchmanager \
            unapplyPatch s "$p" >/dev/null 2>&1 || :
    done
    %{_libexecdir}/%{name}/sound-output.sh disable
fi

%files
%{_libdir}/qt5/qml/bigbob/fun/mediastreams
%{patches}/bigbob.fun-gallery-subtitles
%{patches}/bigbob.fun-lautta-video-controls
/var/lib/environment/nemo/61-video-controls.conf
%dir %{_libexecdir}/%{name}
%{_libexecdir}/%{name}/libgstpulseaudio.so
%{_libexecdir}/%{name}/sound-output.sh
%ghost %attr(0755,root,root) %{_libexecdir}/%{name}/libgstpulseaudio.so.original
%ghost %attr(0644,root,root) %{_libexecdir}/%{name}/installed.md5
%{_datadir}/licenses/%{name}

%changelog
* Mon Dec 28 2026 Stéphane COLIN <bigbob.fun@gmail.com> 1.0.0-1.bigbob.fun
- First public release
