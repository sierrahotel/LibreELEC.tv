#!/bin/sh

PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon pvr.hts >mymake.log 2>mymake.errors.log && \
  find target -type f -name 'pvr.hts-*.zip' >result.log &
  
