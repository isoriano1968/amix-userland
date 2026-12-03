#!/bin/sh
# lamecubeamiga42 -- LameCubeAMIGA42, the second oldskool AMIX intro (TinyGL,
# music by mikmod).   lamecubeamiga42 [module]    ESC or q quits
# The module defaults to /opt/lamercubeamix/paranoimia.mod; without it, silent.
PATH=/usr/local/bin:$PATH; export PATH	# mikmod: not on the PATH of a CDE terminal
DISPLAY=${DISPLAY:-:0}; export DISPLAY
cd /opt/lamercubeamix && exec ./LameCubeAMIGA42 "$@"
