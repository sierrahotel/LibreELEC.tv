#!/bin/sh

PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon inputstream.adaptive >out.log 2>err.log &
