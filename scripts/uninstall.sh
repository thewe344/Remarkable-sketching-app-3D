#!/bin/sh
# Removes what deploy.sh installed. XOVI, AppLoad and your sketches stay; the sketches are in
# /home/root/.local/share/orbiline.
#
#   scripts/uninstall.sh [user@host]     default host: root@10.11.99.1 (USB)
set -eu
ssh "${1:-root@10.11.99.1}" 'rm -rf /home/root/xovi/exthome/appload/orbiline /home/root/.orbiline-new'
echo "removed; tap Reload in AppLoad"
