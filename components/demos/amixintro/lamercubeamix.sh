#!/bin/sh
# lamercubeamix -- LamerCubeAMIX, the oldskool AMIX intro (OpenGL on Mesa 18
# + GLUT, music by mikmod).   lamercubeamix [module]      ESC or q quits
# The module defaults to /opt/lamercubeamix/paranoimia.mod; without it, silent.
PATH=/usr/local/bin:$PATH; export PATH	# mikmod: not on the PATH of a CDE terminal
DISPLAY=${DISPLAY:-:0}; export DISPLAY
# Mesa 18 needs more address space than the default limits give
ulimit -d 98304
ulimit -v 131072
cd /opt/lamercubeamix && exec ./LamerCubeAMIX "$@"
