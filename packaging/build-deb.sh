#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build lunduke-calculator_1.2.0-5_amd64.deb.
# dpkg-buildpackage writes the package into the parent directory, so the
# build runs from a temporary copy when that parent is not writable.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
parent=$(dirname "$root")
arch=$(dpkg-architecture -qDEB_HOST_ARCH)
debname="lunduke-calculator_1.2.0-5_${arch}.deb"

build_here() {
  rm -rf debian/.debhelper debian/files debian/*.substvars \
    debian/lunduke-calculator debian/debhelper-build-stamp
  dpkg-buildpackage -us -uc -b
}

if [ -w "$parent" ]; then
  cd "$root"
  build_here
  cp -f "$parent/$debname" "$root/$debname"
else
  work=$(mktemp -d)
  trap 'rm -rf "$work"' EXIT
  mkdir -p "$work/src"
  tar -C "$root" \
    --exclude=./build \
    --exclude=./obj-* \
    --exclude=./debian/.debhelper \
    --exclude=./debian/lunduke-calculator \
    --exclude='*.deb' \
    -cf - . | tar -C "$work/src" -xf -
  cd "$work/src"
  build_here
  cp -f "$work/$debname" "$root/$debname"
fi
echo "Built $root/$debname"
