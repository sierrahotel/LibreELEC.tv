#!/bin/sh

PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/build kodi >mymake.log 2>mymake.errors.log && \
  find build.LibreELEC-RPi4.aarch64-* \
    -path '*/install_pkg/kodi-*/usr/lib/kodi/kodi.bin' >result.log &
