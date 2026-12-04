#!/bin/sh
# lamecubesun -- LameCubeSUN, LameCubeAMIGA42 with a bouncing Sun logo (TinyGL,
# music by mikmod).   lamecubesun [module]    ESC or q quits
# The Sun logo is read from /opt/lamercubeamix/logos/sun.tga (not packaged).
PATH=/usr/local/bin:$PATH; export PATH	# mikmod: not on the PATH of a CDE terminal
DISPLAY=${DISPLAY:-:0}; export DISPLAY
cd /opt/lamercubeamix && exec ./LameCubeSUN "$@"
