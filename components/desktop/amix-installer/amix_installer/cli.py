"""Command line: the window by default; --plan, --apply and --net without GTK."""
import argparse
import os
import sys

from . import __version__


def main(argv=None):
    ap = argparse.ArgumentParser(prog="amix-installer")
    ap.add_argument("--profile", help="load this profile at start")
    ap.add_argument("--source", metavar="HDF", help="read this core HDF at start (read-only)")
    ap.add_argument("--out", metavar="DIR", help="folder for the new disks")
    ap.add_argument("--kickstart", metavar="ROM",
                    help="your A3000 Kickstart ROM, for the FS-UAE configuration")
    ap.add_argument("--patch-disk", metavar="ADF",
                    help="your AmigaUNIX 2.1 patch disk image, applied when the core lacks it")
    ap.add_argument("--repo", metavar="DIR", help="the AMIX package repository (else AMIX_REPO)")
    ap.add_argument("--no-fs-uae-list", action="store_true",
                    help="do not add \"AMIX Installer\" to FS-UAE's configurations")
    ap.add_argument("--plan", action="store_true", help="print the plan and exit (no window)")
    ap.add_argument("--apply", action="store_true",
                    help="write what this version can (no window); needs --source and --out")
    ap.add_argument("--net", action="store_true",
                    help="serve the network install for the disks --apply wrote (no window; "
                    "needs --source and --out), or for --running; runs until AMIX reports "
                    "DONE or Ctrl-C")
    ap.add_argument("--running", choices=("fs-uae", "amiga"),
                    help="install into an AMIX that runs now, in FS-UAE on this computer or "
                    "on an Amiga on the LAN (with --net: no disks are written)")
    ap.add_argument("--vscode-only", action="store_true",
                    help="only the VS Code agent: a console system VS Code develops for")
    ap.add_argument("--agent-only", action="store_true",
                    help="with --running: set the clock (setclk) and install or update the "
                    "VS Code agent, nothing else (no base set, no package client)")
    ap.add_argument("--fs-uae-config", metavar="FILE",
                    help="with --running fs-uae: the FS-UAE configuration AMIX runs with; "
                    "its empty data disk (SCSI ID 1) gets its file system in the install")
    ap.add_argument("--add-data-disk", metavar="SIZE", nargs="?", const="1g",
                    help="with --fs-uae-config: write an empty AMIX data disk (default 1g; "
                    "512m, 1g or 2g) beside its core disk and add it on SCSI ID 1, then exit; "
                    "restart FS-UAE with it before the install")
    ap.add_argument("--with-motif", action="store_true",
                    help="with --agent-only: also the Motif and X11 run time (desktop/motif, "
                    "x11/x11r6.3) that Motif and CDE programs need")
    ap.add_argument("--fs-uae-telnet", type=int, metavar="PORT",
                    help="the FS-UAE configuration forwards this computer's 127.0.0.1:PORT to "
                    "AMIX's telnet (default 2323; 0: none)")
    ap.add_argument("--fs-uae-ftp", type=int, metavar="PORT",
                    help="the same for AMIX's ftp (default 2121; 0: none)")
    ap.add_argument("--serve", action="store_true",
                    help="serve the AMIX package repository (--repo, else the usual one) to "
                    "AMIX machines over HTTP on port 8069, and answer the Software Center's "
                    "Find on Network, until Ctrl-C (no window)")
    ap.add_argument("--local", action="store_true",
                    help="with --serve: only this computer (FS-UAE), not the network")
    ap.add_argument("--port", type=int, default=8069, help="with --serve: the HTTP port (8069)")
    ap.add_argument("--build", nargs="+", metavar="COMPONENT",
                    help="build these amix-userland components here and publish them into the "
                         "local repository (~/.local/share/amix-installer/repo), which --serve serves")
    ap.add_argument("--build-list", action="store_true",
                    help="list the components that are new or newer than the repository")
    ap.add_argument("--from", dest="build_from", metavar="SOURCE",
                    help="with --build/--build-list: an amix-userland checkout, or a git URL[#ref] "
                         "(default: the project's GitHub repository)")
    ap.add_argument("--screenshot", metavar="DIR",
                    help="render every step to DIR/*.png and quit (tests)")
    ex = ap.add_mutually_exclusive_group()
    ex.add_argument("--overwrite", action="store_true",
                    help="replace files of the same name in --out, also ones the installer did "
                         "not write (never the source HDF)")
    ex.add_argument("--backup", action="store_true",
                    help="keep files of the same name in --out as <name>.<date>-<time>.bak")
    ap.add_argument("--yes", action="store_true",
                    help="with --build or --apply: answer yes to the requirements check (install "
                         "the missing host packages with pkexec or sudo, build the requirements "
                         "the repository lacks); without it the check asks on the terminal")
    ap.add_argument("--version", action="version", version="%(prog)s " + __version__)
    args = ap.parse_args(argv)
    if args.build or args.build_list:
        from . import build
        return build.main_cli(args.build_from, args.build or [], list_only=args.build_list,
                              yes=args.yes)
    if args.serve:
        from . import plan, serve
        repo = args.repo or plan.default_repo()
        if not repo:
            print("amix-installer: %s" % plan.NO_REPO, file=sys.stderr)
            return 1
        from . import build
        merge = None
        if os.path.abspath(repo) == os.path.abspath(build.LOCAL_REPO):
            def merge():        # the bundled repository's newer packages, once serving
                try:
                    build.ensure_local_repo(build.bundled_repo(), None, print)
                except build.BuildError as e:
                    print("amix-installer: %s" % e, file=sys.stderr)
        return serve.main_cli(os.path.abspath(repo), port=args.port, local=args.local,
                              after_start=merge)
    if args.local:
        print("amix-installer: --local goes with --serve", file=sys.stderr)
        return 1
    # every command-line action runs here: only none of them opens the window
    if args.plan or args.apply or args.net or args.add_data_disk:
        return run_plan(args)
    from .app import main as gui
    return gui(args)


def run_plan(args):
    from . import hdf, model, plan, profile, safety
    cfg = model.Config()
    if args.profile:
        try:
            cfg, msgs = profile.load(args.profile)
        except (OSError, ValueError) as e:
            print("amix-installer: %s: not a profile (%s)" % (args.profile, e), file=sys.stderr)
            return 1
        for m in msgs:
            print("profile: %s" % m, file=sys.stderr)
    paths = {}
    if args.add_data_disk:
        from . import fsuae
        sizes = {"512m": 512 << 20, "1g": 1 << 30, "2g": 2 << 30}
        if not args.fs_uae_config or args.add_data_disk not in sizes:
            print("amix-installer: --add-data-disk SIZE (512m, 1g, 2g) needs --fs-uae-config FILE",
                  file=sys.stderr)
            return 1
        try:
            out = fsuae.add_data_disk(args.fs_uae_config, sizes[args.add_data_disk])
        except (ValueError, OSError) as e:
            print("amix-installer: %s" % e, file=sys.stderr)
            return 1
        print("data disk: %s, added to %s on SCSI ID %d (the old file: %s%s)\n"
              "Quit FS-UAE and start it again with this configuration, then run the install."
              % (out, args.fs_uae_config, fsuae.DATA_SCSI_ID, args.fs_uae_config,
                 fsuae.KEPT_SUFFIX))
        return 0
    if args.fs_uae_config and args.running != "fs-uae":
        print("amix-installer: --fs-uae-config goes with --running fs-uae", file=sys.stderr)
        return 1
    if args.fs_uae_config:
        paths["fs_uae_config"] = os.path.abspath(args.fs_uae_config)
    for key in ("fs_uae_telnet", "fs_uae_ftp"):
        v = getattr(args, key)
        if v is not None:
            if not 0 <= v < 65536:
                print("amix-installer: --%s: a port, 0 to 65535" % key.replace("_", "-"), file=sys.stderr)
                return 1
            paths[key] = v
    if args.running:
        if args.running == "fs-uae":
            # the machine is FS-UAE's A3000, its network card the A2065: a
            # running AMIX is reached over it
            cfg.sel["mach"], cfg.sel["accel"] = "uae", "none"
            cfg.on["hw_a2065"] = True
            cfg.sel["net"] = "net2065"
        cfg.sel["src"] = "run"
        paths["running"] = args.running
        cfg.normalize()
    if args.vscode_only:
        model.vscode_only(cfg)
    if args.agent_only:
        if not args.running:
            print("amix-installer: --agent-only needs --running fs-uae or --running amiga",
                  file=sys.stderr)
            return 1
        model.agent_only(cfg, motif=args.with_motif)
    elif args.with_motif:
        print("amix-installer: --with-motif goes with --agent-only", file=sys.stderr)
        return 1
    if args.source:
        paths["core_hdf"] = os.path.abspath(args.source)
        try:
            cfg.source = hdf.inspect(paths["core_hdf"], probes=model.all_probes())
        except (OSError, hdf.NotAnImage, hdf.UfsError) as e:
            print("amix-installer: %s: %s" % (args.source, e), file=sys.stderr)
            return 1
        cfg.normalize()
    if args.out:
        paths["out_dir"] = os.path.abspath(args.out)
    if args.kickstart:
        paths["kickstart"] = os.path.abspath(args.kickstart)
    if args.patch_disk:
        paths["patch_disk"] = os.path.abspath(args.patch_disk)
    if args.repo:
        paths["repo"] = os.path.abspath(args.repo)
    if args.no_fs_uae_list:
        paths["fsuae_add"] = False
    # files that exist in --out: the profile's choice, or the flag's
    if getattr(args, "backup", False):
        cfg.sel["existing"] = "backup"
    if getattr(args, "overwrite", False):
        cfg.sel["existing"] = "overwrite"
        paths["overwrite_confirmed"] = True
    if args.apply or args.net:
        # the requirements check: what this computer lacks for the plan is
        # installed only on a yes (the terminal, --yes)
        from . import preflight
        for _ in range(3):
            answer = preflight.ask_terminal(preflight.install_check(cfg, paths), yes=args.yes)
            if answer != "again":
                break
        if answer != "go":
            return 1
        print("")
    pl = plan.make_plan(cfg, paths, written=args.net)
    if args.net:
        return run_net(cfg, pl, paths)
    print(pl.text())
    if pl.existing:
        print("\nIn %s already (%s):" % (paths.get("out_dir"), "kept as .bak" if
                                         cfg.sel.get("existing") == "backup" else "replaced"))
        for n, mine in pl.existing:
            print("  %s%s" % (n, "" if mine else "  (not written by the installer)"))
    if pl.problems:
        return 1
    if not args.apply:
        return 0
    if not pl.complete:
        print("\nThis version writes the parts marked available (no '-'); the others follow.")

    def prog(frac, title, text):
        sys.stderr.write("\r%3d%%  %-40.40s %-30.30s" % (frac * 100, title, text))
        sys.stderr.flush()

    try:
        res = plan.execute(pl, prog, lambda t: print("\n" + t if t.startswith("==") else t))
    except (OSError, safety.Refused) as e:
        print("\namix-installer: stopped: %s (nothing half-written is left)" % e, file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\namix-installer: cancelled (nothing half-written is left)", file=sys.stderr)
        return 130
    sys.stderr.write("\n")
    for n, h in sorted(res.items()):
        print("%s  %s" % (h, n))
    return 0


def run_net(cfg, pl, paths=None):
    """The network install page without a window: the disks are written, FS-UAE
    boots them, AMIX fetches the bootstrap and the packages from here."""
    import time
    from . import hdf, netinstall, plan
    if pl.problems:
        print("\n".join("! " + p for p in pl.problems), file=sys.stderr)
        return 1
    net = [a for a in pl.actions if isinstance(a, plan.NetInstall)]
    if not net or not net[0].repo:
        print("amix-installer: %s (or --repo DIR)" % plan.NO_REPO, file=sys.stderr)
        return 1
    why = netinstall.not_ready(net[0].repo)
    if why:
        print("amix-installer: %s" % why, file=sys.stderr)
        return 1
    real = cfg.in_place()
    try:
        if real and (paths or {}).get("fs_uae_config"):
            data_disk = netinstall.running_data_disk(cfg, paths["fs_uae_config"])
        else:
            data_disk = None if real else netinstall.fs_uae_data_disk(pl)
    except (OSError, hdf.NotAnImage) as e:
        print("amix-installer: the data disk: %s (run --apply first)" % e, file=sys.stderr)
        return 1
    # AMIX in FS-UAE (disks written here, or a running one with --running
    # fs-uae) reaches this computer as 10.0.2.2; an Amiga over the LAN
    emu = not real or (paths or {}).get("running") == "fs-uae"
    host = netinstall.FS_UAE_HOST if emu else netinstall.lan_address()
    try:
        s = netinstall.Session(cfg, net[0].repo, host=host, data_disk=data_disk, log=print,
                               kernel=None if real else netinstall.plan_kernel(pl),
                               patch=(paths or {}).get("patch_disk"),
                               report=netinstall.report_path(pl))
        s.start()
    except OSError as e:
        print("amix-installer: the servers cannot start: %s" % e, file=sys.stderr)
        return 1
    print("repository: %s" % net[0].repo)
    if data_disk:
        print("data disk: %s" % netinstall.data_disk_text(data_disk))
    print("\nAs root at the AMIX console, type:\n")
    for c in s.commands():
        print("    " + c)
    print("")
    if s.agent_key_file:
        print("VS Code agent key: %s (VS Code: AMIX: Set Agent Key)\n" % s.agent_key_file)
    sys.stdout.flush()
    try:
        while not (s.done or s.failed):
            time.sleep(0.5)
        if s.failed:
            time.sleep(5)       # AMIX sends the end of its log right after FAILED
            advice = netinstall.room_advice(s.failure, emu, (paths or {}).get("fs_uae_config"))
            if advice:
                print("amix-installer: %s" % advice, file=sys.stderr)
    except KeyboardInterrupt:
        print("\namix-installer: stopped", file=sys.stderr)
        return 130
    finally:
        s.stop()
    return 1 if s.failed else 0
