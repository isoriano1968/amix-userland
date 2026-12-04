#!/bin/sh
# install.sh -- (on the A3000, as root, in a copy of cde-apps/amixnext with
# cde-apps/panel beside it) put NeXT (amixnext) in place: the program, its
# CDE files and the control in the AMIX panel.  The emulator itself
# (z3660ARM_Core_next.bin, c1next setuid root) comes from emulators/c1next.
# .dd disk images and Rev_*.BIN ROMs get their icons and Open in the File
# Manager.  Then Restart Workspace Manager; the Application Manager entry
# comes with the next login (or Application Manager, Reload Applications).
set -e
cp amixnext /opt/amix/bin/amixnext.new
chmod 755 /opt/amix/bin/amixnext.new
mv /opt/amix/bin/amixnext.new /opt/amix/bin/amixnext
for d in /etc/dt/appconfig/types/C /etc/dt/appconfig/icons/C /etc/dt/appconfig/appmanager/C/Desktop_Apps; do
	[ -d $d ] || mkdir -p $d     # AMIX mkdir -p fails on existing ones
done
cp amixnext.dt amixnext.fp /etc/dt/appconfig/types/C/
cp icons/*.pm /etc/dt/appconfig/icons/C/     # AmixNeXT and the file types: NeXTDisk, NeXTROM
: > /etc/dt/appconfig/appmanager/C/Desktop_Apps/AmixNeXT
chmod 755 /etc/dt/appconfig/appmanager/C/Desktop_Apps/AmixNeXT
echo "installed: /opt/amix/bin/amixnext, amixnext.dt (action + .dd/ROM types), icons, Desktop_Apps/AmixNeXT"
echo "File Manager shows the new types after File > Reload Actions (or the next login)"
[ -u /opt/amix/bin/c1next ] || echo "note: /opt/amix/bin/c1next (emulators/c1next, setuid root) is not installed yet"
# every CDE application of ours is in the AMIX subpanel (panel/amix.fp)
(cd ../panel && sh install.sh)
