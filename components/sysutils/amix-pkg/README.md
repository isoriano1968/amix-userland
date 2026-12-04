# pkg: the AMIX IPS client

`pkg` installs and checks packages on AMIX from an IPS repository: the
format OpenIndiana's `pkgsend` and `pkgrepo` write, served by any HTTP
server or read from a folder. The plan is in
[IPS-INSTALLER-PLAN.md](../../../doc/plans/IPS-INSTALLER-PLAN.md), the
formats in [IPS-CLIENT-DESIGN.md](../../../doc/plans/IPS-CLIENT-DESIGN.md).

Version 0.5: the read side, the write side, several origins, search and the CPU check;
0.5.7 adds `pkg adopt`; 0.5.9 honours a require's revision (`@18.3.6,2.1-22`).

    pkg set-publisher -O http://192.168.0.10/amix amix   # or file:///path, or a folder
    pkg set-publisher -g URL       # a mirror more; -G URL (or '*') removes one (all)
    pkg set-publisher --disable-origin URL   # kept, not used; --enable-origin
    pkg unset-publisher            # every origin forgotten
    pkg publisher [-t]             # the origins, on/off, the one in use (-t: tabs)
    pkg refresh                    # the catalog (the first origin that answers),
                                   # its SHA-1 signatures checked
    pkg list [-a] [-u] [-H] [-t]   # installed; -a everything; -u updates; -t tabs:
                                   # name, version, iu flags, cpu, newest, requires, summary
    pkg search [-t] text           # name or summary holds text
    pkg info [-r] name[@version]   # -r: from the repository
    pkg contents [-r] [-m] [-t file|dir|link] name
    pkg verify [-q] [name...]      # files, sizes, SHA-512/256, modes, owners, links

    pkg install [-n] name[@version]...   # with what they require
    pkg update [-n] [name...]            # all installed, without names
    pkg uninstall [-n] name...           # refused while another package needs it
    pkg autoremove [-n]                  # what nothing requires and was not asked for
    pkg adopt [-n] [--replace-differing] [--fix-attrs] name[@version]...
                                         # take files already on disk (below)
    pkg history

A name may be a pattern with `*`, `?` and `[...]`, matched as IPS does
against the whole name or a part of it after a `/`: `pkg list 'gnu/*'`,
`pkg info '*bash'`; install takes the catalog's matches, update and
uninstall the installed ones.

A package for the 68060 only (`set name=org.amix.cpu value=68060`) is refused on a
machine whose kernel names no 68060 (uname); `PKG_CPU=060|030` decides in tests.
A package that needs a board (`set name=org.amix.hw value=z3660-core1`,
alternatives with `|`) is refused on a machine without it. `amix-hw` (also
in this package) prints the boards the drivers report: `z3660` (the Z3660's
RTG), `z3660-core1` (programs on its ARM core 1) and `zz9000` (the MNT
ZZ9000); `amix-hw -q TAG` answers by exit status; `PKG_HW=tag,tag` (or
`none`) decides in tests. Such a package keeps its CDE files in
`/etc/dt/appconfig-hw/TAG`; `/etc/dt/config/Xsession.d/0013.amix-hw` adds
that directory to the session's search path only when the board is there,
so its panel controls and App Manager entries show only with the board.

`pkg update` without names holds back an installed package whose newest
version this machine cannot run (68060 only, or a board it lacks): it keeps
its version, the line says why (and, when nothing needs it, how to remove
it), and everything else is updated. Named, such an update is refused.
`pkg install NAME` notes NAME in `var/pkg/requested` (from 0.5.3 on); `pkg
autoremove` removes what no installed package requires and was not asked
for, again until nothing more goes (pkg itself stays). An image from before
0.5.3 has no such record: autoremove then only lists the true leaves (what no
installed package requires), marking those whose newest version cannot run
here and the libraries, and removes nothing.

Every change is checked first: no path of another IPS package, of stock
AMIX or an SVR4 package (`/var/sadm/install/contents`; directories may be
shared), and no file nobody owns is overwritten, and 100 MB stay free on each
file system it writes to (`--min-free MB`). Files are written as `<path>.pkgtmp`, checked
(size, SHA-512/256) and renamed after a journal's commit point; an
interrupted change is undone or finished by the next one. A configuration
file you changed stays; the package's goes beside it as `.new`. A file you
changed is never removed: it is kept as `.pkgsave`.

A file may move between packages: when the package that has it now drops it
in its new version, both are changed in one run (an installed owner with a
newer version is updated along), the old path removed before the new file is
renamed in. When `sysutils/amix-pkg` itself has an update, pkg installs that
alone first and runs the same command again as the new pkg.

`-R root` works on an image below another root (tests, a mounted disk);
`PKG_IMAGE` does the same. Without it, pkg changes nothing but AMIX.

## pkg adopt: files that are there already

Software put on a machine by `amix-install` (tar) or by hand is owned by
nobody, and `pkg install` refuses to write over it. `pkg adopt` installs a
package taking what is on disk:

- a path whose type and content are the manifest's (a file's size and
  SHA-512/256, a symbolic link's target, a hard link's inode, a directory)
  is recorded as the package's and not written (its mtime stays);
- a configuration file (`preserve=`) changed here stays as it is (`kept`);
  a later `pkg update` puts the package's beside it as `.new`, as always;
- a missing path is installed as `pkg install` does;
- a path that differs is listed, and nothing is changed (exit 3);
  `--replace-differing` installs the package's over it, through the
  journal (`.pkgtmp`, then renamed at the commit point), no copy kept;
- a directory where a file or link belongs, a file where a directory
  belongs, or an unreadable file is `blocked`: nothing replaces it (exit 1);
- mode, owner or group of an adopted file or directory that are not the
  manifest's are listed (`attrs`) and kept; `--fix-attrs` sets them (at
  the commit, from the journal).

The package is then installed as `pkg install` leaves it
(`var/pkg/installed`, `paths`, `requested`, `history`), with the
requirements it lists that are not installed yet (adopted the same way):
`pkg verify`, `pkg update` and `pkg uninstall` work on it. Paths of
another IPS package or an SVR4 package are refused as `pkg install` does;
an installed package is left alone (`installed  NAME VERSION: nothing to
adopt`). Nothing is ever removed. Without `@version` the newest version
is taken; name the version the files came from to adopt it exactly, then
`pkg update`.

Output: one line for each package of the change (`adopt      STEM
VERSION`, or `update` for an installed owner of one of its paths, as
`pkg install` does), then per package one line per path and a count:

    adopt    /PATH                     the same (listed with -n or -v only)
    kept     /PATH  (configuration, changed here: stays as it is)
    differ   /PATH  (WHY)              content differs | size N, should be M |
                                       points to X, should be Y | a file,
                                       should be a symbolic link to X | ...
    missing  /PATH
    blocked  /PATH  (WHY)
    attrs    /PATH  mode 0700, should be 0755[; owner N, should be NAME][ (set)]
    STEM: A adopt, D differ, M missing, K kept, T attrs, B blocked

`-n` then ends with `N files, K kB to write (dry run: nothing changed)`;
a run writes the same as `pkg install` after it (`.new` notes). Exit
status: 0 adopted (or, with `-n`, would be); 1 a conflict, a `blocked`
path, too little space, a package not in the catalog or not for this
machine (nothing changed); 2 usage; 3 paths differ and
`--replace-differing` was not given (nothing changed, the list above).

    pkg adopt -n 'x11/*'                 # what would happen
    pkg adopt x11/motif@2.3.8            # take it as it is
    pkg adopt --replace-differing desktop/cde

## Build and test

    make build    # the AMIX binary: gcc 14 cross, the 68020-68060 baseline, zlib
    make test     # host build, unit tests (FIPS hash vectors, JSON, actions,
                  # versions, adopt_check) and tests/run.sh against tests/repo:
                  # 227 checks, conflicts, preserved files, update, uninstall,
                  # adopt, crashes
    make stage

`tests/repo` is a small repository published with OpenIndiana's `pkgsend`
(demo/hello 1.0 and 1.1, library/world): the catalog format and the
signatures come from the real tool. The SHA-1 and SHA-512/256 code is
built in, without OpenSSL.

HTTP is `src/http.c`, plain HTTP/1.0 without TLS: stock AMIX has no
`/dev/urandom`, so OpenSSL (and libcurl with it) cannot start there.
Every payload is checked against the hash in its manifest. `pkg http get
URL [FILE]` and `pkg http put URL` are what the AMIX Installer's bootstrap
uses instead of curl. Free space is checked on every file system a change
writes to, so `/usr/local` on a data disk (a symlink) counts there.
