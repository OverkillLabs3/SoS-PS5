#!/usr/bin/env bash
# Makes the macOS package: release/SonsOfSparta-PS5-<version>-macos.dmg
#
#   SOS_VULKAN_DIR=<folder> SOS_SDL3_LIBRARY=<file> SOS_SDL3_INCLUDE=<folder> bash packaging/macos/package.sh [version]
#
# It needs a finished build (SOS_BUILD_DIR, default build) and, all x86_64:
# * a folder with the Khronos Vulkan loader and MoltenVK: libvulkan.1.dylib, libMoltenVK.dylib and MoltenVK_icd.json with
#   "library_path": "./libMoltenVK.dylib"
# * libSDL3.0.dylib for the launcher, and the folder with SDL3/SDL.h of the same version
# No game files go into the package. The way the package is made follows driveclub-recomp (GPL-2.0, same as this project).
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.."
version=${1:-dev-$(git rev-parse --short HEAD)}
build=${SOS_BUILD_DIR:-build}
vulkan=${SOS_VULKAN_DIR:?set it to the folder with libvulkan.1.dylib, libMoltenVK.dylib and MoltenVK_icd.json}
sdl=${SOS_SDL3_LIBRARY:?set it to an x86_64 libSDL3.0.dylib}
sdl_include=${SOS_SDL3_INCLUDE:?set it to the folder with SDL3/SDL.h}
for f in "$build/core/relinker/relinker" "$build/core/macos/sos-mac" "$build/core/libs/libs/libc.prx" \
         "$sdl" "$sdl_include/SDL3/SDL.h" "$vulkan/libvulkan.1.dylib" "$vulkan/libMoltenVK.dylib" "$vulkan/MoltenVK_icd.json"; do
    [ -f "$f" ] || { echo "Missing $f" >&2; exit 1; }
done

echo 'Building the launcher ...'
cmake -S launcher/shell/posix -B "$build/launcher" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=x86_64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=13.3 -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON -DCMAKE_INSTALL_RPATH=@loader_path \
    -DCMAKE_CXX_FLAGS="-ffile-prefix-map=$PWD=." -DIMGUI_DIR="$PWD/3rdparty/imgui" -DSDL3_DIR="$PWD/packaging/macos/sdl3" \
    -DSOS_SDL3_LIBRARY="$sdl" -DSOS_SDL3_INCLUDE="$sdl_include" >/dev/null
ninja -C "$build/launcher" >/dev/null

name=SonsOfSparta-PS5-$version-macos
stage=$PWD/$build/macos-package
app="$stage/Sons of Sparta.app"
resources=$app/Contents/Resources
engine=$resources/engine/core
rm -rf -- "$stage"
mkdir -p "$app/Contents/MacOS" "$engine/relinker" "$engine/macos/vulkan" "$engine/libs/libs" "$resources/tools/sos_linux" "$resources/docs/licences" "$resources/launcher/art" "$resources/launcher/fonts"

# The same places as in the build tree, which is where tools/sos_linux looks.
install -m755 "$build/core/relinker/relinker" "$engine/relinker/"
install -m755 "$build/core/macos/sos-mac" "$engine/macos/"
install -m755 "$build"/core/libs/libs/*.prx "$engine/libs/libs/"
install -m755 "$vulkan/libvulkan.1.dylib" "$vulkan/libMoltenVK.dylib" "$engine/macos/vulkan/"
install -m644 "$vulkan/MoltenVK_icd.json" "$engine/macos/vulkan/"
install -m644 tools/sos_linux/*.py "$resources/tools/sos_linux/"
install -m755 packaging/macos/AppRun packaging/macos/start-game "$resources/"
install -m755 "$build/launcher/launcher" "$resources/launcher/"
install -m755 "$sdl" "$resources/launcher/libSDL3.0.dylib"
# The debug entries name the object files on the machine that built them.
strip -S "$resources/launcher/launcher" "$engine/relinker/relinker" "$engine/macos/sos-mac" "$engine"/libs/libs/*.prx 2>/dev/null
install -m644 launcher/shell/art/*.jpg "$resources/launcher/art/"
install -m644 launcher/shell/posix/*.ttf launcher/shell/posix/OFL.txt "$resources/launcher/fonts/"
python3 packaging/macos/launcher_json.py launcher/shell/game.json "$version" > "$resources/launcher/launcher.json"
install -m644 LICENSE packaging/macos/THIRD_PARTY_NOTICES.txt "$resources/docs/"
for library in 3rdparty/*/; do
    for text in "$library"LICENSE "$library"LICENSE.txt "$library"LICENSE.TXT "$library"LICENSE.md "$library"copyright; do
        # The file system may not tell .txt from .TXT, which only copies the same text twice.
        [ ! -f "$text" ] || install -m644 "$text" "$resources/docs/licences/$(basename "$library").txt"
    done
done
printf '%s\n' "$version" > "$resources/version.txt"
printf '#!/bin/bash\nexec "$(cd -- "$(dirname -- "$0")/../Resources" && pwd)/AppRun" "$@"\n' > "$app/Contents/MacOS/SonsOfSparta"
chmod 755 "$app/Contents/MacOS/SonsOfSparta"
cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>Sons of Sparta</string>
<key>CFBundleIdentifier</key><string>io.github.overkilllabs3.sonsofsparta-ps5</string>
<key>CFBundleExecutable</key><string>SonsOfSparta</string>
<key>CFBundleIconFile</key><string>SonsOfSparta</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$version</string>
<key>CFBundleVersion</key><string>$version</string>
<key>LSMinimumSystemVersion</key><string>13.3</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST

iconset=$stage/SonsOfSparta.iconset
mkdir "$iconset"
for size in 16 32 128 256 512; do
    sips -z $size $size launcher/shell/posix/icon.png --out "$iconset/icon_${size}x$size.png" >/dev/null
    sips -z $((size * 2)) $((size * 2)) launcher/shell/posix/icon.png --out "$iconset/icon_${size}x$size@2x.png" >/dev/null
done
iconutil -c icns "$iconset" -o "$resources/SonsOfSparta.icns"
rm -r -- "$iconset"

echo 'Checking the libraries ...'
oldest=13.3  # as in Info.plist
bad=0
while IFS= read -r f; do
    case $(file -b "$f") in *Mach-O*) ;; *) continue ;; esac
    case $(lipo -archs "$f") in *x86_64*) ;; *) echo "  not x86_64: ${f#"$resources"/}"; bad=1 ;; esac
    needs=$(otool -arch x86_64 -l "$f" | awk '/LC_BUILD_VERSION/ {b = 1} /LC_VERSION_MIN_MACOSX/ {v = 1} b && $1 == "minos" || v && $1 == "version" {print $2; exit}')
    if [ "$(printf '%s\n' "$needs" "$oldest" | sort -V | tail -n 1)" != "$oldest" ]; then echo "  needs macOS $needs: ${f#"$resources"/}"; bad=1; fi
    if [ -z "${CI:-}" ] && grep -qF "$HOME" "$f"; then echo "  has a path of this machine: ${f#"$resources"/}"; bad=1; fi
    while IFS= read -r dep; do
        case $dep in
            /usr/lib/*|/System/*) ;;
            @rpath/*|@loader_path/*|@executable_path/*)
                [ "${dep##*/}" = "${f##*/}" ] || [ -f "$engine/libs/libs/${dep##*/}" ] || [ -f "$(dirname "$f")/${dep##*/}" ] || { echo "  ${f#"$resources"/} needs $dep"; bad=1; } ;;
            *) echo "  ${f#"$resources"/} points outside: $dep"; bad=1 ;;
        esac
    done < <(otool -arch x86_64 -L "$f" | tail -n +2 | awk '{print $1}')
done < <(find "$engine" "$resources/launcher" -type f)
[ "$bad" = 0 ] || { echo 'The package is not complete.' >&2; exit 1; }

echo 'Signing ...'
while IFS= read -r f; do
    case $(file -b "$f") in *Mach-O*) codesign --force --sign - "$f" 2>/dev/null ;; esac
done < <(find "$engine" "$resources/launcher" -type f)
codesign --force --sign - "$app"
codesign --verify --strict "$app"

echo 'Making the disk image ...'
ln -s /Applications "$stage/Applications"
cp packaging/macos/README-macOS.txt "$stage/READ ME.txt"
mkdir -p release
hdiutil create -volname 'Sons of Sparta' -srcfolder "$stage" -format UDZO -ov "release/$name.dmg" >/dev/null
(cd release && shasum -a 256 "$name.dmg" > "$name.dmg.sha256")
echo "Package: release/$name.dmg ($(du -h "release/$name.dmg" | cut -f1))"
