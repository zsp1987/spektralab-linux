#!/usr/bin/env bash
# build-appimage.sh -- package SpektraLabQt into an x86_64 AppImage.
#
#   ./packaging/linux/build-appimage.sh [--build-dir <dir>] [--out-dir <dir>] [--qmake <path>] [--version <ver>]
set -euo pipefail

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build_dir="$repo/build/linux-qt"
out_dir="$repo/build/appimage"
qmake_bin="${QMAKE:-}"
version=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    --build-dir)
      build_dir="$2"; shift 2 ;;
    --out-dir)
      out_dir="$2"; shift 2 ;;
    --qmake)
      qmake_bin="$2"; shift 2 ;;
    --version)
      version="$2"; shift 2 ;;
    -h|--help)
      echo "usage: $0 [--build-dir <dir>] [--out-dir <dir>] [--qmake <path>] [--version <ver>]"
      exit 0 ;;
    *)
      echo "unknown option: $1" >&2; exit 2 ;;
  esac
done

if [[ -z "$version" ]]; then
  version="$(git -C "$repo" rev-parse --short=8 HEAD 2>/dev/null || echo dev)"
fi

if [[ -z "$qmake_bin" ]]; then
  if [[ -n "${Qt6_DIR:-}" && -x "${Qt6_DIR}/bin/qmake6" ]]; then
    qmake_bin="${Qt6_DIR}/bin/qmake6"
  elif [[ -n "${Qt6_DIR:-}" && -x "${Qt6_DIR}/bin/qmake" ]]; then
    qmake_bin="${Qt6_DIR}/bin/qmake"
  elif command -v qmake6 >/dev/null 2>&1; then
    qmake_bin="$(command -v qmake6)"
  elif command -v qmake >/dev/null 2>&1; then
    qmake_bin="$(command -v qmake)"
  else
    echo "error: could not locate qmake6 or qmake; pass --qmake <path>" >&2
    exit 1
  fi
fi

app_bin="$build_dir/app/SpektraLabQt"
app_resources="$build_dir/app/resources"
app_licenses="$build_dir/app/licenses"

if [[ ! -x "$app_bin" || ! -d "$app_resources" || ! -d "$app_licenses" ]]; then
  echo "error: built Qt app artifacts missing under $build_dir/app; run ./build-linux-qt.sh first" >&2
  exit 1
fi

mkdir -p "$out_dir"
out_dir="$(cd "$out_dir" && pwd)"
appdir="$out_dir/AppDir"
rm -rf "$appdir"
mkdir -p \
  "$appdir/usr/bin" \
  "$appdir/usr/share/spektralab" \
  "$appdir/usr/share/applications"

cp -a "$app_bin" "$appdir/usr/bin/SpektraLabQt"
cp -a "$app_resources" "$appdir/usr/share/spektralab/resources"
cp -a "$app_licenses" "$appdir/usr/share/spektralab/licenses"
for size in 16 32 48 64 128 256 512; do
  mkdir -p "$appdir/usr/share/icons/hicolor/${size}x${size}/apps"
  cp -a "$repo/packaging/linux/icons/spektralab-linux-${size}.png" \
    "$appdir/usr/share/icons/hicolor/${size}x${size}/apps/spektralab-linux.png"
done
cp -a "$repo/packaging/linux/spektralab-linux.desktop" \
  "$appdir/usr/share/applications/spektralab-linux.desktop"

tools_dir="$repo/build/deps/linuxdeploy"
mkdir -p "$tools_dir"

download_tool() {
  local name="$1" url="$2" dest="$tools_dir/$1"
  if [[ ! -x "$dest" ]]; then
    echo "Downloading $name..." >&2
    curl -fsSL --retry 3 -o "$dest.partial" "$url"
    chmod +x "$dest.partial"
    mv "$dest.partial" "$dest"
  fi
}

download_tool "linuxdeploy-x86_64.AppImage" \
  "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage"
download_tool "linuxdeploy-plugin-qt-x86_64.AppImage" \
  "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage"

export PATH="$tools_dir:$PATH"
export APPIMAGE_EXTRACT_AND_RUN=1
export QMAKE="$qmake_bin"
export QML_SOURCES_PATHS="$repo/windows_UI/qml"
# Exclude optional KDE kimageformats plugins (e.g. kimg_jxr.so -> missing libjpegxr.so)
# when packaging from a desktop system that has kimageformats installed.
export LINUXDEPLOY_EXCLUDED_LIBRARIES="${LINUXDEPLOY_EXCLUDED_LIBRARIES:-kimg_*.so;libjpegxr.so*}"

qt_plugins_dir="$("$qmake_bin" -query QT_INSTALL_PLUGINS)"

extra_deploy_args=()
if [[ -d "$qt_plugins_dir/wayland-graphics-integration-client" ]]; then
  shopt -s nullglob
  wgic_plugins=("$qt_plugins_dir/wayland-graphics-integration-client/"*.so)
  shopt -u nullglob
  if [[ ${#wgic_plugins[@]} -gt 0 ]]; then
    mkdir -p "$appdir/usr/plugins/wayland-graphics-integration-client"
    cp -a "${wgic_plugins[@]}" "$appdir/usr/plugins/wayland-graphics-integration-client/"
    extra_deploy_args+=(--deploy-deps-only "$appdir/usr/plugins/wayland-graphics-integration-client")
  fi
fi

if [[ -z "${EXTRA_PLATFORM_PLUGINS:-}" ]]; then
  extra_platform_plugins=""
  for plugin in libqoffscreen.so libqwayland.so libqwayland-generic.so libqwayland-egl.so; do
    if [[ -f "$qt_plugins_dir/platforms/$plugin" ]]; then
      extra_platform_plugins+="${extra_platform_plugins:+;}$plugin"
    fi
  done
  if [[ -n "$extra_platform_plugins" ]]; then
    export EXTRA_PLATFORM_PLUGINS="$extra_platform_plugins"
  fi
fi

if [[ -z "${EXTRA_QT_MODULES:-}" ]]; then
  extra_qt_modules=""
  for mod in wayland-decoration-client wayland-graphics-integration-client wayland-shell-integration; do
    if [[ -d "$qt_plugins_dir/$mod" ]]; then
      extra_qt_modules+="${extra_qt_modules:+;}$mod"
    fi
  done
  if [[ -n "$extra_qt_modules" ]]; then
    export EXTRA_QT_MODULES="$extra_qt_modules"
  fi
fi

if [[ -z "${NO_STRIP:-}" && -f /etc/os-release ]]; then
  if grep -qiE '^(ID|ID_LIKE)=.*arch' /etc/os-release; then
    # Arch/CachyOS binaries carry DT_RELR relocations that linuxdeploy's older bundled strip rejects.
    export NO_STRIP=true
  fi
fi

output_appimage="$out_dir/SpektraLab-Linux-${version}-x86_64.AppImage"
rm -f "$output_appimage" "$output_appimage.sha256" "$out_dir/test.AppImage"
export OUTPUT="$output_appimage"
export LDAI_OUTPUT="$output_appimage"

"$tools_dir/linuxdeploy-x86_64.AppImage" \
  --appdir "$appdir" \
  --desktop-file "$appdir/usr/share/applications/spektralab-linux.desktop" \
  --icon-file "$appdir/usr/share/icons/hicolor/512x512/apps/spektralab-linux.png" \
  "${extra_deploy_args[@]}" \
  --plugin qt \
  --output appimage

if [[ ! -f "$appdir/usr/plugins/wayland-graphics-integration-client/libqt-plugin-wayland-egl.so" ]]; then
  echo "error: libqt-plugin-wayland-egl.so missing from $appdir/usr/plugins/wayland-graphics-integration-client" >&2
  exit 1
fi

(cd "$out_dir" && sha256sum "$(basename "$output_appimage")" > "$(basename "$output_appimage").sha256")
echo "AppImage built: $output_appimage"
