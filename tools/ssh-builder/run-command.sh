#!/bin/bash
set -euo pipefail

# Never evaluate SSH_ORIGINAL_COMMAND as shell text or accept arbitrary arguments.
case "${SSH_ORIGINAL_COMMAND:-}" in
    probe|build) action="$SSH_ORIGINAL_COMMAND" ;;
    *) echo 'Only the exact commands probe and build are accepted.' >&2; exit 64 ;;
esac

export HOME=/home/builder
export IDF_PATH=/opt/esp/idf
export IDF_TOOLS_PATH=/opt/esp
# sshd starts sessions with a fresh environment rather than the image entrypoint's PATH.
source "$IDF_PATH/export.sh" >/dev/null
cd /project

if [[ "$action" == probe ]]; then
    printf 'BATDOG_BUILDER_OK\n'
    id -un
    idf.py --version
    exit 0
fi

export IDF_TARGET=esp32
# A kernel lock releases even if SSH disconnects or a build fails.
exec 9>/home/builder/build.lock
if ! flock -n 9; then
    echo 'Another SSH build is running; wait for it to finish.' >&2
    exit 75
fi
exec python /project/tools/container_build.py
