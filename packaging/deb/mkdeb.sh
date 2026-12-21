#!/bin/sh
# .deb from the linux env's program, for the host arch:
#   sh packaging/deb/mkdeb.sh .pio/build/linux/program v0.15.0 amd64 [OUTDIR]
set -e
umask 022

bin=$1
ver=${2#v}
arch=$3
out=${4:-.}

[ -f "$bin" ] || { echo "usage: $0 BINARY VERSION ARCH [OUTDIR]" >&2; exit 2; }
case "$arch" in amd64|arm64) ;; *) echo "arch: amd64 or arm64" >&2; exit 2 ;; esac
case "$ver" in ""|*[!0-9A-Za-z.+~-]*|[!0-9]*) echo "version: $ver" >&2; exit 2 ;; esac
ver=$(echo "$ver" | sed 's/-/~/')   # 0.15.0-RC1 sorts before 0.15.0

here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$out"
out=$(cd "$out" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
pkg=$tmp/pkg

install -d "$pkg/DEBIAN" "$pkg/usr/bin" "$pkg/usr/lib/systemd/system" "$pkg/usr/lib/udev/rules.d" "$pkg/usr/lib/modules-load.d" "$pkg/usr/share/doc/espgeiger"
install -s -m 0755 "$bin" "$pkg/usr/bin/espgeiger"
install -m 0644 "$here/espgeiger.service" "$pkg/usr/lib/systemd/system/espgeiger.service"
install -m 0644 "$here/60-espgeiger.rules" "$pkg/usr/lib/udev/rules.d/60-espgeiger.rules"
install -m 0644 "$here/modules-load.conf" "$pkg/usr/lib/modules-load.d/espgeiger.conf"
install -m 0644 "$here/copyright" "$pkg/usr/share/doc/espgeiger/copyright"
install -m 0755 "$here/config" "$here/postinst" "$here/prerm" "$here/postrm" "$pkg/DEBIAN/"
install -m 0644 "$here/templates" "$pkg/DEBIAN/"

# dpkg-shlibdeps wants a debian/control to exist
mkdir "$tmp/debian"
: > "$tmp/debian/control"
deps=$(cd "$tmp" && dpkg-shlibdeps -O -e"$pkg/usr/bin/espgeiger" | sed 's/^shlibs:Depends=//')
[ -n "$deps" ] || { echo "dpkg-shlibdeps found no libraries" >&2; exit 1; }
size=$(du -sk "$pkg" | cut -f1)

sed -e "s|@VERSION@|$ver|" -e "s|@ARCH@|$arch|" -e "s|@SIZE@|$size|" -e "s|@DEPENDS@|$deps|" \
    "$here/control.in" > "$pkg/DEBIAN/control"

dpkg-deb --root-owner-group -Zxz --build "$pkg" "$out/espgeiger_${ver}_${arch}.deb"
