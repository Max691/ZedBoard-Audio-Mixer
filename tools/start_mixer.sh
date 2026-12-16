#!/bin/sh
set -eu
cd "$(dirname "$0")"
if ! grep -qs '^AUDIO_MIXER$' /sys/class/uio/uio*/name; then
    insmod ./uio_pdrv_genirq.ko of_id=generic-uio
fi
printf 'Kernel: '
uname -r
grep -H '^AUDIO_MIXER$' /sys/class/uio/uio*/name
if [ "$#" -eq 0 ]; then set -- s16le; fi
exec ./mixer "$@"
