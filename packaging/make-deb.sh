#!/bin/bash
# Build a .deb of the current tree using the repository's own Debian
# packaging (packaging/debian/).
#
# Usage:
#   packaging/make-deb.sh
#
# Runs on any Debian/Ubuntu system that has the compile-time build
# dependencies (see README "Compilation -> Dependencies"); the script installs
# debhelper plus those dependencies itself, so it also works inside a
# disposable container on a host that lacks them:
#
#   docker run --rm -v "$PWD":"$PWD" -w "$PWD" ubuntu:24.04 \
#       bash packaging/make-deb.sh
#
# (Mount the repository at the same absolute path inside and outside the
# container; the repository root is derived from this script's location.)
#
# Output: build/flameshot_<version>_amd64.deb (plus .buildinfo/.changes).
set -u
export DEBIAN_FRONTEND=noninteractive

# Fork release stamp. Bump this when rebuilding a changed tree so that
# upgrades order correctly (e.g. 15.0.0-1+fork3 -> 15.0.0-1+fork4).
FORK_VERSION="15.0.0-1+fork7"

REPO=$(cd "$(dirname "$0")/.." && pwd)
cd "$REPO" || exit 1

echo "=== [1/5] install build dependencies (skipped when present) ==="
DEPS="build-essential cmake git qt6-base-dev qt6-svg-dev qt6-tools-dev qt6-tools-dev-tools debhelper ccache"
missing=0
for p in $DEPS; do
    dpkg-query -W -f='${Status}' "$p" 2>/dev/null |
      grep -q "install ok installed" || missing=1
done
if [ "$missing" -eq 1 ]; then
    apt-get update -qq >/dev/null 2>&1
    apt-get install -y -qq --no-install-recommends $DEPS >/dev/null 2>&1
fi
dpkg-query -W -f 'debhelper ${Version}\n' debhelper 2>/dev/null || { echo "FATAL: debhelper unavailable"; exit 1; }

# debhelper builds single-threaded by default; parallelize the compile.
export DEB_BUILD_OPTIONS="parallel=$(nproc)"

# Persistent compiler cache across disposable build containers: the repository
# is mounted into the container, so a cache under build/ survives runs and
# repeat builds get near-instant compile hits. cmake/Cache.cmake enables
# ccache automatically (ENABLE_CACHE=ON) once the binary is on PATH.
export CCACHE_DIR="$REPO/build/.ccache"
export CCACHE_MAXSIZE=2G

echo "=== [2/5] stage debian/ from packaging/debian ==="
rm -rf debian
cp -a packaging/debian debian || { echo "FATAL: copy failed"; exit 1; }

# Stamp the fork version into the changelog. This edits the staged COPY only,
# so the tracked packaging/debian/changelog stays untouched.
sed -i "1s/(15\.0\.0-1)/($FORK_VERSION)/" debian/changelog
echo "changelog version line -> $(head -1 debian/changelog)"

# Fix runtime deps for the t64 Qt transition (Ubuntu 24.04 / Debian 12+): the
# Qt6 runtime libs carry t64 names there (libqt6core6t64, ...) while upstream
# hardcodes the non-t64 names, which makes the package uninstallable on those
# distros. Let dpkg-shlibdeps compute the library deps for the build distro
# and drop the hardcoded lines it supersedes. Non-library deps (hicolor-icon-
# theme, qt6-qpa-plugins) are kept. libqt6svg6 and libqt6sql6-sqlite are
# re-added explicitly: the binary loads them at runtime through plugins (the
# SVG icon engine and the QSQLITE driver) that shlibdeps does not see.
sed -i \
  -e '/^# \${shlibs:Depends},$/d' \
  -e 's/^Depends:$/Depends:\n ${shlibs:Depends},/' \
  -e '/^ libqt6/d' \
  -e '/^ libc6 (/d' \
  -e '/^ libgcc-s1 (/d' \
  -e '/^ libstdc++6 (/d' \
  -e 's/^ qt6-qpa-plugins (>= 6\.2\.4~),$/&\n libqt6svg6 (>= 6.2.4~),\n libqt6sql6-sqlite (>= 6.2.4~),/' \
  debian/control
echo "--- staged control Depends block ---"
sed -n '/^Depends:/,/^[A-Z]/p' debian/control | head -12

echo "=== [3/5] dpkg-buildpackage -us -uc -b ==="
mkdir -p "$REPO/build"
BUILD_START=$SECONDS
dpkg-buildpackage -us -uc -b > "$REPO/build/make-deb.log" 2>&1
RC=$?
echo "dpkg-buildpackage rc=$RC in $((SECONDS - BUILD_START))s"
echo "--- last 30 log lines ---"
tail -n 30 "$REPO/build/make-deb.log"

echo "=== [4/5] collect artifacts + cleanup source tree ==="
mv -f ../flameshot_*.deb       "$REPO/build/" 2>/dev/null && echo "moved .deb"       || echo "(no .deb in parent)"
mv -f ../flameshot_*.buildinfo "$REPO/build/" 2>/dev/null || true
mv -f ../flameshot_*.changes   "$REPO/build/" 2>/dev/null || true
rm -rf "$REPO/debian" "$REPO"/obj-* 2>/dev/null || true

echo "=== [5/5] result ==="
ls -la "$REPO"/build/*.deb 2>/dev/null || { echo "NO .deb PRODUCED"; exit 1; }
# Newest by name (fork stamps sort ascending), not the first alphabetically.
DEB=$(ls "$REPO"/build/*.deb | tail -1)
echo "--- dpkg-deb --info $DEB ---"
dpkg-deb --info "$DEB" 2>/dev/null | head -30