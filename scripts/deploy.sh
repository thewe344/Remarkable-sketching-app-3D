#!/bin/sh
# Installs Orbiline as an AppLoad app over SSH, replacing an earlier version.
# Writes only to /home/root/xovi/exthome/appload/orbiline on the tablet.
#
#   scripts/deploy.sh [--check] [user@host]     default host: root@10.11.99.1 (USB)
#
# --check only looks at the tablet and changes nothing.
# ORBILINE_BUILD names the build directory (default: build-rm2).
set -eu

check=
if [ "${1:-}" = --check ]; then check=1; shift; fi
host=${1:-root@10.11.99.1}
root=$(cd "$(dirname "$0")/.." && pwd)
binary=${ORBILINE_BUILD:-$root/build-rm2}/orbiline-rm2

ssh "$host" sh -s <<'REMOTE'
echo "model:   $(cat /sys/devices/soc0/machine 2>/dev/null || echo unknown) ($(uname -m))"
grep -h VERSION /etc/os-release | sed 's/^/os:      /'
status=0
if [ "$(uname -m)" != armv7l ]; then echo "error: not a reMarkable 2"; status=1; fi
if [ ! -d /home/root/xovi/exthome/appload ]; then
    echo "error: AppLoad's app directory /home/root/xovi/exthome/appload is missing"; status=1
fi
if [ ! -s /home/root/xovi/exthome/qt-resource-rebuilder/hashtab ]; then
    echo "warning: no hashtab; run /home/root/xovi/rebuild_hashtable before starting XOVI"
fi
if [ -S /tmp/qtfb.sock ]; then echo "appload: running"
else echo "appload: not running; start XOVI with /home/root/xovi/start"; fi
exit $status
REMOTE
[ -z "$check" ] || exit 0

[ -f "$binary" ] || { echo "error: $binary is missing; build it first (see README)" >&2; exit 1; }
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$binary" "$stage/orbiline"
cp "$root/platform/rm2/app/external.manifest.json" "$root/platform/rm2/app/icon.png" "$stage/"
chmod 755 "$stage" "$stage/orbiline"

# Unpacked beside its destination first, so a lost connection leaves the old version.
tar -C "$stage" -cf - . | ssh "$host" '
    set -e
    new=/home/root/.orbiline-new
    app=/home/root/xovi/exthome/appload/orbiline
    rm -rf "$new"
    mkdir "$new"
    tar -C "$new" -xf -
    test -x "$new/orbiline" && test -f "$new/external.manifest.json"
    rm -rf "$app"
    mv "$new" "$app"'
echo "installed; open AppLoad and tap Reload"
