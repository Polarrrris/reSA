#!/usr/bin/env bash
# pack.sh BUILD RWVK SYSROOT OUT.zip: the PortMaster package of an aarch64 build. No game files.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
build=$(cd "$1" && pwd) rwvk=$(cd "$2" && pwd) sysroot=$(cd "$3" && pwd) out=$(realpath -m "$4")
[[ ! -e $out ]] || { echo "$out exists" >&2; exit 1; }
stage=$(mktemp -d)
cp "$here/Grand Theft Auto San Andreas.sh" "$here/README.md" "$here/port.json" "$stage"
cp -r "$here/gtasa" "$stage"
port=$stage/gtasa
mkdir "$port/librw" "$port/libs" "$port/licenses"
llvm-strip -o "$port/gta_sa" "$build/gta_sa"
llvm-strip -o "$port/librw/libgtasa_librw_ui.so" "$build/librw/libgtasa_librw_ui.so"
chmod 755 "$port/gta_sa" "$stage/Grand Theft Auto San Andreas.sh"
# SDL2, OpenAL and the Vulkan loader are the system's.
for lib in libogg.so.0 libvorbis.so.0 libvorbisfile.so.3; do
  cp -L "$sysroot/usr/lib/aarch64-linux-gnu/$lib" "$port/libs/"
done
cp "$here/../../../LICENSE" "$port/licenses/reSA.txt"
cp "$rwvk/LICENSE" "$port/licenses/librw.txt"
cp "$rwvk/src/vulkan/ext/include/LICENSE-vma.txt" "$port/licenses/vma.txt"
cp "$sysroot/usr/share/doc/libogg0/copyright" "$port/licenses/libogg.txt"
cp "$sysroot/usr/share/doc/libvorbis0a/copyright" "$port/licenses/libvorbis.txt"
(cd "$stage" && zip -qr "$out" .)
echo "$out, staged in $stage"
