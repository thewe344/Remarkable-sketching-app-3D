#!/bin/sh
# Copies the exported pictures and 3D models from the tablet. Changes nothing on it.
#
#   scripts/get-exports.sh [user@host] [folder]
#
# The default host is root@10.11.99.1 (USB). The default folder is the phone's downloads in
# Termux (after termux-setup-storage), and otherwise ./orbiline-exports.
set -eu

host=${1:-root@10.11.99.1}
if [ -n "${2:-}" ]; then folder=$2
elif [ -d "$HOME/storage/downloads" ]; then folder=$HOME/storage/downloads/orbiline
else folder=orbiline-exports; fi
mkdir -p "$folder"
ssh "$host" 'cd /home/root/.local/share/orbiline/exports && tar -cf - .' | tar -C "$folder" -xf -
echo "copied to $folder:"
ls "$folder"
