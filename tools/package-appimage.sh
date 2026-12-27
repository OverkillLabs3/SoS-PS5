#!/usr/bin/env bash
# Stages the Linux build and packs it into an AppImage. No game files go in.
#
#   package-appimage.sh --version <v> --build <build folder> --launcher <built launcher> --out <folder>
#
# Run it on Debian or Ubuntu with the system's python3, whose standard library is bundled, so the player needs
# neither Python nor a compiler. The launcher is built from launcher/shell/posix.
set -euo pipefail
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
while [ $# -gt 0 ]; do
    case $1 in
        --version) version=$2 ;; --build) build=$2 ;; --launcher) launcher=$2 ;; --out) out=$2 ;;
        *) echo "Unknown option $1" >&2; exit 1 ;;
    esac
    shift 2
done
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
sos=$stage/usr/share/sos
mkdir -p "$stage/usr/bin" "$stage/usr/lib" "$sos/tools" "$sos/build/core/libs/libs" "$sos/build/core/relinker" "$out"

cp -a "$build"/core/libs/libs/*.prx "$sos/build/core/libs/libs/"
cp -a "$build/core/relinker/relinker" "$sos/build/core/relinker/"
strip --strip-debug "$sos"/build/core/libs/libs/*.prx "$sos/build/core/relinker/relinker"
mkdir "$sos/tools/sos_linux"
cp "$repo"/tools/sos_linux/*.py "$sos/tools/sos_linux/"
install -m755 "$repo/tools/sos_linux/start-game" "$stage/usr/bin/start-game"
cp "$repo/LICENSE" "$sos/"

# Only what the tool needs of Python.
python=$(readlink -f /usr/bin/python3)
name=$(basename "$python")
install -m755 "$python" "$stage/usr/bin/python3"
cp -a "/usr/lib/$name" "$stage/usr/lib/"
rm -rf "$stage/usr/lib/$name"/{config-*,ensurepip,idlelib,lib2to3,pydoc_data,test,tkinter,turtledemo,unittest,_pyrepl,sitecustomize.py}
rm -f "$stage/usr/lib/$name"/lib-dynload/{_bz2,_curses,_curses_panel,_dbm,_gdbm,_hashlib,_lzma,_sqlite3,_ssl,_tkinter,_uuid,readline}.*
# Its libraries go in a folder of their own: in usr/lib they would take the place of the host's in every program.
private=$stage/usr/lib/$name/lib
mkdir "$private"
for file in "$stage/usr/bin/python3" "$stage/usr/lib/$name"/lib-dynload/*.so; do ldd "$file"; done |
    awk '$2 == "=>" && $1 !~ /^(libc|libm|linux-vdso)\.so/ {print $3}' | sort -u | while read -r file; do cp -L "$file" "$private/"; done
patchelf --set-rpath "\$ORIGIN/../lib/$name/lib" "$stage/usr/bin/python3"
for file in "$stage/usr/lib/$name"/lib-dynload/*.so; do patchelf --set-rpath '$ORIGIN/../lib' "$file"; done
find "$stage/usr/lib/$name" -name __pycache__ -prune -exec rm -rf {} +
PYTHONHOME=$stage/usr PYTHONPATH=$sos "$stage/usr/bin/python3" -m compileall -q --invalidation-mode unchecked-hash "$stage/usr/lib/$name" "$sos/tools"

"$repo/launcher/shell/posix/build-appimage.sh" --id SonsOfSparta-PS5 --title "Sons of Sparta" --version "$version" --stage "$stage" \
    --game "$repo/launcher/shell/game.json" --art "$repo/launcher/shell/art" --launcher "$launcher" --out "$out"
