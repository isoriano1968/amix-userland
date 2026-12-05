/*
 * amixnext -- NeXT: the CDE front end of the NeXT emulator on the Z3660's
 * ARM core 1 (emulators/c1next: Previous, by way of BMNeXT).  Choose the
 * machine, the ROM and the SCSI disks, then Start: a window opens where the
 * NeXT's screen is (the RTG overlay, drawn by core 1, never through X), and
 * the window's keys and mouse go to the NeXT.
 *
 * The board is c1next's (root, /dev/z3660rtg); amixnext runs it and talks to
 * it through a pipe, one command a line (see c1next.c).
 *
 * In the NeXT's window:
 *   click                  the NeXT gets the mouse (the X pointer hides; the
 *                          NeXT draws its own)
 *   Left Amiga + Right Amiga, or both mouse buttons held 2 s
 *                          gives keyboard and mouse back to CDE
 *   keys                   as on a NeXT keyboard in the same places: Amiga
 *                          keys = Command, Alt = Alternate, Ctrl = Control,
 *                          F10 or Del = the NeXT's power key, F5/F6 volume
 *                          (the kernel takes Alt/Amiga + Help, Alt + F-keys
 *                          and Alt + Esc before X: never use those)
 *
 * The NeXT's disk on stock Z3660 firmware: upload the image to the SD card
 * (the Z3660's web page), name it in z3660cfg.txt as an hdf with a SCSI ID,
 * and choose "Z3660 SCSI ID n" for SCSI disk 0: AMIX sees that unit as a raw
 * disk and c1next serves it to core 1.
 *
 * The disks: a name starting with "SD:" is a file on the Z3660's SD card
 * (SD:next/os42.dd; core 0 reads it for core 1, which needs a Z3660 firmware
 * with the block server), anything else a file on AMIX (served by c1next:
 * slower, and the image must fit AMIX's disk).
 *
 * The AmixNeXT folder, ~/Documents/AmixNeXT (made at start):
 *   ROMs/  Disks/  amixnext.log
 * The "..." dialogs open in the field's folder; a file in its folder is
 * shown and stored by its name alone.  Files on the command line (Open in
 * the File Manager, a drop on the panel): a ROM (128 KB or 64 KB .BIN) goes
 * into ROM, a disk image (.dd .img .hd .iso) into the first free disk; with
 * a disk among them the NeXT starts at once.
 *
 * The last setup in ~/.amixnext (one key=value a line).
 *
 *   amixnext [-start] [FILE ...]   -start: start the last setup at once
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <time.h>
#include <X11/Intrinsic.h>
#include <X11/StringDefs.h>
#include <X11/Shell.h>
#include <X11/keysym.h>
#include <Xm/Xm.h>
#include <Xm/Form.h>
#include <Xm/RowColumn.h>
#include <Xm/Label.h>
#include <Xm/TextF.h>
#include <Xm/PushB.h>
#include <Xm/ToggleB.h>
#include <Xm/FileSB.h>
#include <Xm/DrawingA.h>
#include <Xm/Separator.h>

#define C1NEXT      "/opt/amix/bin/c1next"
#define PIC_W       1120
#define PIC_H       832
#define NDISK       3       /* SCSI targets 0, 1 (disks) and 2 (CD-ROM) */

static XtAppContext app;
static Widget top, mach_menu, mach_btn[4], mem_menu, mem_btn[4], scsi_menu, scsi_btn[8], tf_rom, tf_disk[NDISK], tg_color, tg_ro,
              b_start, b_stop, b_reset, b_power, status, emu_shell, emu_area;
static const char *machines[4] = { "cube030", "cube", "station", "turbo" };
static const char *mach_labels[4] = { "NeXT Computer (68030)", "NeXTcube (68040)", "NeXTstation (68040)",
                                      "NeXTstation Turbo (68040)" };
static int machine = 2;
static const int mems[4] = { 8, 16, 32, 64 };
static int mem = 2;
/* SCSI disk 0 from a Z3660 SCSI ID (an hdf on the SD card, in z3660cfg.txt):
   -1 = the field */
static int scsi_id = -1;
static pid_t child = -1;
static FILE *to_c1;
static int from_c1 = -1;
static XtInputId in_id;
static int grabbed, held_lamiga, held_ramiga, buttons;
static Cursor blank;

/* --- the AmixNeXT folder: ~/Documents/AmixNeXT --- */
enum { D_ROM, D_DISK, D_N };
static const char *dir_names[D_N] = { "ROMs", "Disks" };
static char base_dir[1024];

static const char *folder(int d)
{
    static char p[D_N][1100];

    sprintf(p[d], "%s/%s", base_dir, dir_names[d]);
    return p[d];
}

static void folders_make(void)
{
    const char *h = getenv("HOME");
    char p[1100];
    FILE *f;
    int d;

    sprintf(p, "%.900s/Documents", h ? h : "/tmp");
    mkdir(p, 0755);                     /* existing ones just fail */
    sprintf(base_dir, "%.900s/Documents/AmixNeXT", h ? h : "/tmp");
    mkdir(base_dir, 0755);
    for (d = 0; d < D_N; d++)
        mkdir(folder(d), 0755);
    sprintf(p, "%s/README.txt", base_dir);
    if (access(p, F_OK) != 0 && (f = fopen(p, "w")) != NULL) {
        fprintf(f, "AmixNeXT -- the NeXT on the Z3660's ARM core 1 (NeXT in the AMIX panel).\n\n"
                   "ROMs/   your own NeXT ROMs: Rev_2.5_v66.BIN (68040 machines),\n"
                   "        Rev_3.3_v74.BIN (Turbo), Rev_1.0_v41.BIN (NeXT Computer, 68030)\n"
                   "Disks/  disk images on AMIX (.dd .img .hd), CD images (.iso)\n\n"
                   "Big disks belong on the Z3660's SD card: write SD:next/os42.dd in a\n"
                   "disk field (needs a Z3660 firmware that serves core 1's disks).\n"
                   "amixnext.log: what c1next and core 1 reported, each run with its time.\n");
        fclose(f);
    }
}

static const char *short_name(const char *path, int d)
{
    const char *dir = folder(d);
    size_t n = strlen(dir);

    if (!strncmp(path, dir, n) && path[n] == '/' && path[n + 1] && !strchr(path + n + 1, '/'))
        return path + n + 1;
    return path;
}

static int on_sd(const char *v)
{
    return (v[0] | 0x20) == 's' && (v[1] | 0x20) == 'd' && v[2] == ':';
}

static char *full_name(const char *v, int d)
{
    char *p = XtMalloc((Cardinal)(strlen(v) + 1100));

    if (*v && !strchr(v, '/') && !on_sd(v))
        sprintf(p, "%s/%s", folder(d), v);
    else
        strcpy(p, v);
    return p;
}

static void set_field(Widget t, const char *v, int d)
{
    XmTextFieldSetString(t, (char *)short_name(v, d));
}

/* --- settings: ~/.amixnext --- */
static char *settings_path(void)
{
    static char p[1024];
    const char *h = getenv("HOME");

    sprintf(p, "%.1000s/.amixnext", h ? h : "/tmp");
    return p;
}

static void settings_load(void)
{
    FILE *f = fopen(settings_path(), "r");
    char line[1200], *v;
    int i;

    if (!f)
        return;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\n")] = 0;
        if (line[0] == '#' || !(v = strchr(line, '=')))
            continue;
        *v++ = 0;
        if (!strcmp(line, "machine"))
            for (i = 0; i < 4; i++)
                if (!strcmp(v, machines[i]))
                    machine = i;
        if (!strcmp(line, "mem"))
            for (i = 0; i < 4; i++)
                if (atoi(v) == mems[i])
                    mem = i;
        if (!strcmp(line, "rom")) set_field(tf_rom, v, D_ROM);
        if (!strncmp(line, "disk", 4) && line[4] >= '0' && line[4] < '0' + NDISK && !line[5])
            set_field(tf_disk[line[4] - '0'], v, D_DISK);
        if (!strcmp(line, "color")) XmToggleButtonSetState(tg_color, atoi(v), False);
        if (!strcmp(line, "ro")) XmToggleButtonSetState(tg_ro, atoi(v), False);
        if (!strcmp(line, "scsi") && atoi(v) >= -1 && atoi(v) <= 6) scsi_id = atoi(v);
    }
    fclose(f);
}

static void settings_save(void)
{
    FILE *f = fopen(settings_path(), "w");
    char *s;
    int i;

    if (!f)
        return;
    fprintf(f, "# amixnext's last setup (names alone are in ~/Documents/AmixNeXT/...)\n");
    fprintf(f, "machine=%s\nmem=%d\n", machines[machine], mems[mem]);
    fprintf(f, "rom=%s\n", s = XmTextFieldGetString(tf_rom)); XtFree(s);
    for (i = 0; i < NDISK; i++) {
        fprintf(f, "disk%d=%s\n", i, s = XmTextFieldGetString(tf_disk[i]));
        XtFree(s);
    }
    fprintf(f, "color=%d\nro=%d\nscsi=%d\n", XmToggleButtonGetState(tg_color), XmToggleButtonGetState(tg_ro), scsi_id);
    fclose(f);
}

static void say(const char *s)
{
    XmString x = XmStringCreateLocalized((char *)s);

    XtVaSetValues(status, XmNlabelString, x, NULL);
    XmStringFree(x);
}

/* --- to c1next --- */
static void send(const char *fmt, int a, int b)
{
    if (!to_c1)
        return;
    fprintf(to_c1, fmt, a, b);
    fputc('\n', to_c1);
    fflush(to_c1);
}

/* --- keys: X keysyms to USB HID usages (keyboard page), which core 1's
   keymap (BMNeXT's keymap.c) turns into the NeXT's keys --- */
#define U_LCTRL     0xE0
#define U_LSHIFT    0xE1
#define U_LALT      0xE2
#define U_LGUI      0xE3    /* left Command */
#define U_RCTRL     0xE4
#define U_RSHIFT    0xE5
#define U_RALT      0xE6
#define U_RGUI      0xE7    /* right Command */

static int usage(KeySym k)
{
    if (k >= XK_a && k <= XK_z) return 0x04 + (int)(k - XK_a);
    if (k >= XK_A && k <= XK_Z) return 0x04 + (int)(k - XK_A);
    if (k >= XK_1 && k <= XK_9) return 0x1E + (int)(k - XK_1);
    if (k >= XK_F1 && k <= XK_F12) return 0x3A + (int)(k - XK_F1);
    if (k >= XK_KP_1 && k <= XK_KP_9) return 0x59 + (int)(k - XK_KP_1);
    switch (k) {
    case XK_0: return 0x27;
    case XK_Return: return 0x28;
    case XK_Escape: return 0x29;
    case XK_BackSpace: return 0x2A;
    case XK_Tab: return 0x2B;
    case XK_space: return 0x2C;
    case XK_minus: return 0x2D;
    case XK_equal: return 0x2E;
    case XK_bracketleft: return 0x2F;
    case XK_bracketright: return 0x30;
    case XK_backslash: return 0x31;
    case XK_semicolon: return 0x33;
    case XK_apostrophe: return 0x34;
    case XK_grave: return 0x35;
    case XK_comma: return 0x36;
    case XK_period: return 0x37;
    case XK_slash: return 0x38;
    case XK_Caps_Lock: return 0x39;
    case XK_Insert: case XK_Help: return 0x49;
    case XK_Home: return 0x4A;
    case XK_Prior: return 0x4B;
    case XK_Delete: return 0x4C;
    case XK_End: return 0x4D;
    case XK_Next: return 0x4E;
    case XK_Right: return 0x4F;
    case XK_Left: return 0x50;
    case XK_Down: return 0x51;
    case XK_Up: return 0x52;
    case XK_KP_Divide: return 0x54;
    case XK_KP_Multiply: return 0x55;
    case XK_KP_Subtract: return 0x56;
    case XK_KP_Add: return 0x57;
    case XK_KP_Enter: return 0x58;
    case XK_KP_0: return 0x62;
    case XK_KP_Decimal: return 0x63;
    case XK_Control_L: return U_LCTRL;
    case XK_Control_R: return U_RCTRL;
    case XK_Shift_L: return U_LSHIFT;
    case XK_Shift_R: return U_RSHIFT;
    case XK_Alt_L: return U_LALT;
    case XK_Alt_R: case XK_Mode_switch: case XK_ISO_Level3_Shift: return U_RALT;
    case XK_Meta_L: case XK_Super_L: return U_LGUI;           /* Left Amiga: Command */
    case XK_Meta_R: case XK_Super_R: case XK_Multi_key: return U_RGUI;  /* Right Amiga */
    }
    return -1;
}

static void ungrab(void)
{
    if (!grabbed)
        return;
    XUngrabPointer(XtDisplay(emu_area), CurrentTime);
    XUngrabKeyboard(XtDisplay(emu_area), CurrentTime);
    XUndefineCursor(XtDisplay(emu_area), XtWindow(emu_area));
    grabbed = 0;
    send("buttons %d", 0, 0);
    send("key %d %d", 0, U_LGUI);           /* the release keys are not left held */
    send("key %d %d", 0, U_RGUI);
    held_lamiga = held_ramiga = 0;
    say("Running. Click into the NeXT to give it the mouse.");
}

static void grab(void)
{
    Display *d = XtDisplay(emu_area);
    Window w = XtWindow(emu_area);

    if (grabbed)
        return;
    XDefineCursor(d, w, blank);
    if (XGrabPointer(d, w, True, PointerMotionMask | ButtonPressMask | ButtonReleaseMask,
                     GrabModeAsync, GrabModeAsync, w, blank, CurrentTime) != GrabSuccess)
        return;
    XGrabKeyboard(d, w, True, GrabModeAsync, GrabModeAsync, CurrentTime);
    XWarpPointer(d, None, w, 0, 0, 0, 0, PIC_W / 2, PIC_H / 2);
    grabbed = 1;
    say("The NeXT has mouse and keyboard: Left Amiga + Right Amiga (or both mouse buttons for 2 s) gives them back.");
}

static void key(int down, KeySym k)
{
    int code;

    if (k == XK_Meta_R || k == XK_Super_R || k == XK_Multi_key)
        held_ramiga = down;
    if (k == XK_Meta_L || k == XK_Super_L)
        held_lamiga = down;
    if (down && held_lamiga && held_ramiga) {
        ungrab();
        return;
    }
    if ((code = usage(k)) >= 0)
        send("key %d %d", down, code);
}

static XtIntervalId both_id;

static void both_held(XtPointer cd, XtIntervalId *id)
{
    (void)cd; (void)id;
    both_id = 0;
    if (grabbed && (buttons & 3) == 3) {
        buttons = 0;
        ungrab();
    }
}

static void area_event(Widget w, XtPointer cd, XEvent *ev, Boolean *cont)
{
    (void)w; (void)cd; (void)cont;
    switch (ev->type) {
    case KeyPress:
    case KeyRelease:
        if (grabbed)
            key(ev->type == KeyPress, XLookupKeysym(&ev->xkey, 0));
        break;
    case ButtonPress:
    case ButtonRelease:
        if (!grabbed) {
            if (ev->type == ButtonPress && child > 0)
                grab();
            break;
        }
        if (ev->xbutton.button >= 1 && ev->xbutton.button <= 3) {
            const int bit = ev->xbutton.button == 1 ? 1 : ev->xbutton.button == 3 ? 2 : 4;

            buttons = ev->type == ButtonPress ? buttons | bit : buttons & ~bit;
            send("buttons %d", buttons, 0);
            if ((buttons & 3) == 3 && !both_id)
                both_id = XtAppAddTimeOut(app, 2000, both_held, NULL);
            else if ((buttons & 3) != 3 && both_id) {
                XtRemoveTimeOut(both_id);
                both_id = 0;
            }
        }
        break;
    case MotionNotify:
        if (grabbed) {
            const int cx = PIC_W / 2, cy = PIC_H / 2;
            const int dx = ev->xmotion.x - cx, dy = ev->xmotion.y - cy;

            if (dx || dy) {
                send("mouse %d %d", dx, dy);
                XWarpPointer(XtDisplay(emu_area), None, XtWindow(emu_area), 0, 0, 0, 0, cx, cy);
            }
        }
        break;
    }
}

/* where the window is, to the overlay */
static void place(void)
{
    Window child_w;
    int x, y;

    if (!emu_area || !XtIsRealized(emu_area))
        return;
    XTranslateCoordinates(XtDisplay(emu_area), XtWindow(emu_area), DefaultRootWindow(XtDisplay(emu_area)),
                          0, 0, &x, &y, &child_w);
    send("place %d %d", x, y);
}

static void shell_event(Widget w, XtPointer cd, XEvent *ev, Boolean *cont)
{
    (void)w; (void)cd; (void)cont;
    if (ev->type == ConfigureNotify)
        place();
    else if (ev->type == UnmapNotify) {
        ungrab();
        send("hide", 0, 0);
    } else if (ev->type == MapNotify) {
        send("show", 0, 0);
        place();
    }
}

/* --- c1next's status lines --- */
static void running(int on)
{
    XtSetSensitive(b_start, !on);
    XtSetSensitive(b_stop, on);
    XtSetSensitive(b_reset, on);
    XtSetSensitive(b_power, on);
}

static void stopped(void)
{
    int st;

    if (in_id) {
        XtRemoveInput(in_id);
        in_id = 0;
    }
    if (to_c1) {
        fclose(to_c1);
        to_c1 = NULL;
    }
    if (from_c1 >= 0) {
        close(from_c1);
        from_c1 = -1;
    }
    if (child > 0 && waitpid(child, &st, 0) == child && WIFEXITED(st)) {
        if (WEXITSTATUS(st) == 3)
            say("The NeXT is already running (another window has it).");
        else if (WEXITSTATUS(st) == 127)
            say("c1next is not installed (emulators/c1next).");
        else if (WEXITSTATUS(st) != 0)
            say("The NeXT could not start: see amixnext.log in ~/Documents/AmixNeXT.");
    }
    child = -1;
    ungrab();
    if (emu_shell)
        XtPopdown(emu_shell);
    running(0);
}

static void from_c1next(XtPointer cd, int *src, XtInputId *id)
{
    static char buf[512];
    static int n;
    int r;

    (void)cd; (void)id;
    r = (int)read(*src, buf + n, sizeof(buf) - 1 - n);
    if (r <= 0) {
        say("The NeXT stopped.");
        stopped();
        return;
    }
    n += r;
    buf[n] = 0;
    for (;;) {
        char *nl = strchr(buf, '\n');
        unsigned long frames, speed, under, reads, hits, st, nst;

        if (!nl)
            break;
        *nl = 0;
        if (!strncmp(buf, "hang", 4)) {
            ungrab();
            say("Core 1 makes no frames any more: Stop, and leave the box as it is (see amixnext.log).");
        } else if (sscanf(buf, "status %lu %lu %lu %lu %lu %lu %lu", &frames, &speed, &under, &reads, &hits,
                          &st, &nst) == 7 && !grabbed) {
            char s[200];

            if (nst == 1)
                sprintf(s, "The NeXT is off or its CPU halted: Reset, or click and press a key.");
            else
                sprintf(s, "Running: %lu%% of a real NeXT, frame %lu, sound gaps %lu, disk reads %lu (cached %lu)",
                        speed, frames, under, reads, hits);
            say(s);
        }
        n -= (int)(nl + 1 - buf);
        memmove(buf, nl + 1, (size_t)n + 1);
    }
    if (n >= (int)sizeof(buf) - 1)
        n = 0;
}

/* --- Start, Stop, Reset, Power --- */
static void start(Widget w, XtPointer cd, XtPointer cb)
{
    char *argv[40], *rom, *disk[NDISK], *v;
    int to[2], from[2], argc = 0, i, x, y, any = 0;
    Window cw;
    static char ns[NDISK][4], ms[8], xs[16], ys[16];

    (void)w; (void)cd; (void)cb;
    if (child > 0)
        return;
    rom = full_name(v = XmTextFieldGetString(tf_rom), D_ROM); XtFree(v);
    for (i = 0; i < NDISK; i++) {
        disk[i] = full_name(v = XmTextFieldGetString(tf_disk[i]), D_DISK);
        XtFree(v);
        any |= *disk[i] != 0;
    }
    any |= scsi_id >= 0;
    if (!*rom) {
        say("A NeXT ROM is needed (~/Documents/AmixNeXT/ROMs).");
        return;
    }
    settings_save();
    XtPopup(emu_shell, XtGrabNone);
    XSync(XtDisplay(emu_area), False);
    XTranslateCoordinates(XtDisplay(emu_area), XtWindow(emu_area), DefaultRootWindow(XtDisplay(emu_area)),
                          0, 0, &x, &y, &cw);
    if (pipe(to) < 0 || pipe(from) < 0) {
        say("No pipe.");
        return;
    }
    argv[argc++] = C1NEXT;
    argv[argc++] = "-v";                /* core 1's messages: into the log */
    argv[argc++] = "-machine";
    argv[argc++] = (char *)machines[machine];
    if (XmToggleButtonGetState(tg_color))
        argv[argc++] = "-color";
    sprintf(ms, "%d", mems[mem]);
    argv[argc++] = "-mem";
    argv[argc++] = ms;
    argv[argc++] = "-rom";
    argv[argc++] = rom;
    if (scsi_id >= 0) {                 /* disk 0: the Z3660 SCSI unit (c1next -zscsi) */
        static char ids[12];

        sprintf(ids, "%d", scsi_id);
        argv[argc++] = "-zscsi";
        argv[argc++] = "0";
        argv[argc++] = ids;
    }
    for (i = 0; i < NDISK; i++) {
        if (!*disk[i] || (i == 0 && scsi_id >= 0))
            continue;
        sprintf(ns[i], "%d", i);
        if (i == NDISK - 1)
            argv[argc++] = "-cd";
        else
            argv[argc++] = on_sd(disk[i]) ? "-sd" : "-hd";
        argv[argc++] = ns[i];
        if (on_sd(disk[i])) {           /* c1next knows "SD:" in capitals */
            static char sd[NDISK][1200];

            sprintf(sd[i], "SD:%.1100s", disk[i] + 3);
            argv[argc++] = sd[i];
        } else
            argv[argc++] = disk[i];
    }
    if (XmToggleButtonGetState(tg_ro))
        argv[argc++] = "-ro";
    sprintf(xs, "%d", x);
    sprintf(ys, "%d", y);
    argv[argc++] = "-at";
    argv[argc++] = xs;
    argv[argc++] = ys;
    argv[argc] = NULL;
    if ((child = fork()) == 0) {
        dup2(to[0], 0);
        dup2(from[1], 1);
        {   /* c1next's and core 1's messages: ~/Documents/AmixNeXT/amixnext.log */
            char lp[1200];
            struct stat st;
            time_t t = time(NULL);
            int lf, k;

            sprintf(lp, "%s/amixnext.log", base_dir);
            lf = open(lp, O_WRONLY | O_CREAT | O_APPEND |
                          (stat(lp, &st) == 0 && st.st_size > 256 * 1024 ? O_TRUNC : 0), 0644);
            if (lf >= 0) {
                dup2(lf, 2);
                close(lf);
                fprintf(stderr, "\n=== %s", ctime(&t));
                for (k = 0; k < argc; k++)
                    fprintf(stderr, "%s%s", k ? " " : "", argv[k]);
                fprintf(stderr, "\n");
                fflush(stderr);
            }
        }
        close(to[0]); close(to[1]); close(from[0]); close(from[1]);
        execv(C1NEXT, argv);
        _exit(127);
    }
    close(to[0]);
    close(from[1]);
    if (child < 0) {
        close(to[1]);
        close(from[0]);
        say("Could not start c1next.");
        return;
    }
    to_c1 = fdopen(to[1], "w");
    from_c1 = from[0];
    in_id = XtAppAddInput(app, from_c1, (XtPointer)XtInputReadMask, from_c1next, NULL);
    running(1);
    say(any ? "Loading the ROM into core 1, starting the NeXT ..."
            : "Starting the NeXT without a disk: it stops in the ROM monitor.");
}

static void stop(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    send("stop", 0, 0);         /* c1next ends: from_c1next sees it */
    say("Stopping ...");
}

static void reset(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    send("reset", 0, 0);
}

static void power(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    send("power", 0, 0);        /* the NeXT's power key: OPENSTEP asks to shut down */
}

static void quit(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cd; (void)cb;
    if (child > 0) {
        send("stop", 0, 0);
        stopped();
    }
    settings_save();
    exit(0);
}

/* --- files given on the command line --- */
static int ext_is(const char *path, const char *ext)
{
    const char *dot = strrchr(path, '.');
    int i;

    if (!dot)
        return 0;
    for (i = 0; ext[i] && dot[1 + i]; i++)
        if ((dot[1 + i] | 0x20) != ext[i])
            return 0;
    return !ext[i] && !dot[1 + i];
}

static int is_rom(const char *path)
{
    struct stat st;

    if (stat(path, &st) != 0)
        return 0;
    return (st.st_size == 131072 || st.st_size == 65536) && (ext_is(path, "bin") || ext_is(path, "rom"));
}

static int take_files(int argc, char **argv)
{
    int i, k, disk = 0, cleared = 0, go = 0;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-start")) {
            go = 1;
            continue;
        }
        if (is_rom(argv[i])) {
            set_field(tf_rom, argv[i], D_ROM);
            continue;
        }
        if (!cleared) {                     /* new disks replace the last session's */
            for (k = 0; k < NDISK; k++)
                XmTextFieldSetString(tf_disk[k], "");
            cleared = 1;
        }
        if (ext_is(argv[i], "iso"))
            set_field(tf_disk[NDISK - 1], argv[i], D_DISK);
        else if (disk < NDISK - 1)
            set_field(tf_disk[disk++], argv[i], D_DISK);
    }
    return disk > 0 || go;
}

static void autostart(XtPointer cd, XtIntervalId *id)
{
    (void)cd; (void)id;
    start(NULL, NULL, NULL);
}

/* --- file choice: in the field's folder (or where its file is) --- */
static int field_dir(Widget t)
{
    XtPointer d;

    XtVaGetValues(t, XmNuserData, &d, NULL);
    return (int)(long)d;
}

static void file_ok(Widget w, XtPointer cd, XtPointer cb)
{
    XmFileSelectionBoxCallbackStruct *c = (XmFileSelectionBoxCallbackStruct *)cb;
    char *name;

    if (XmStringGetLtoR(c->value, XmFONTLIST_DEFAULT_TAG, &name)) {
        set_field((Widget)cd, name, field_dir((Widget)cd));
        XtFree(name);
    }
    XtUnmanageChild(w);
}

static void file_cancel(Widget w, XtPointer cd, XtPointer cb)
{
    (void)cd; (void)cb;
    XtUnmanageChild(w);
}

static void browse(Widget w, XtPointer cd, XtPointer cb)
{
    Widget t = (Widget)cd, d;
    char *v = XmTextFieldGetString(t), *full = full_name(v, field_dir(t)), *slash;
    XmString dir;
    Arg a[1];

    (void)w; (void)cb;
    if (*full && !on_sd(full) && (slash = strrchr(full, '/')) != NULL && slash != full) {
        *slash = 0;
        dir = XmStringCreateLocalized(full);
    } else
        dir = XmStringCreateLocalized((char *)folder(field_dir(t)));
    XtSetArg(a[0], XmNdirectory, dir);
    d = XmCreateFileSelectionDialog(top, "choose", a, 1);
    XmStringFree(dir);
    XtFree(v);
    XtFree(full);
    XtAddCallback(d, XmNokCallback, file_ok, cd);
    XtAddCallback(d, XmNcancelCallback, file_cancel, NULL);
    XtManageChild(d);
}

static void mach_cb(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cb;
    machine = (int)(long)cd;
}

static void scsi_cb(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cb;
    scsi_id = (int)(long)cd - 1;
    XtSetSensitive(tf_disk[0], scsi_id < 0);
}

static void mem_cb(Widget w, XtPointer cd, XtPointer cb)
{
    (void)w; (void)cb;
    mem = (int)(long)cd;
}

static Widget file_row(Widget form, Widget above, const char *label, int dir)
{
    Widget l, t, b;

    l = XtVaCreateManagedWidget(label, xmLabelWidgetClass, form,
        XmNtopAttachment, above ? XmATTACH_WIDGET : XmATTACH_FORM, XmNtopWidget, above, XmNtopOffset, 6,
        XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 8, XmNwidth, 90, XmNalignment, XmALIGNMENT_END, NULL);
    b = XtVaCreateManagedWidget("...", xmPushButtonWidgetClass, form,
        XmNtopAttachment, XmATTACH_OPPOSITE_WIDGET, XmNtopWidget, l,
        XmNrightAttachment, XmATTACH_FORM, XmNrightOffset, 8, NULL);
    t = XtVaCreateManagedWidget("file", xmTextFieldWidgetClass, form,
        XmNtopAttachment, XmATTACH_OPPOSITE_WIDGET, XmNtopWidget, l, XmNtopOffset, -4,
        XmNleftAttachment, XmATTACH_WIDGET, XmNleftWidget, l, XmNleftOffset, 6,
        XmNrightAttachment, XmATTACH_WIDGET, XmNrightWidget, b, XmNrightOffset, 4, XmNcolumns, 40,
        XmNuserData, (XtPointer)(long)dir, NULL);
    XtAddCallback(b, XmNactivateCallback, browse, (XtPointer)t);
    return t;
}

static Widget option_menu(Widget form, const char *name, const char *label, const char **items, int n,
                          Widget *btn, XtCallbackProc cb)
{
    Widget pulldown = XmCreatePulldownMenu(form, (char *)name, NULL, 0), m;
    Arg a[2];
    int i;

    for (i = 0; i < n; i++) {
        btn[i] = XtVaCreateManagedWidget(items[i], xmPushButtonWidgetClass, pulldown, NULL);
        XtAddCallback(btn[i], XmNactivateCallback, cb, (XtPointer)(long)i);
    }
    XtSetArg(a[0], XmNsubMenuId, pulldown);
    XtSetArg(a[1], XmNlabelString, XmStringCreateLocalized((char *)label));
    m = XmCreateOptionMenu(form, (char *)name, a, 2);
    return m;
}

int main(int argc, char **argv)
{
    static const char *mem_labels[4] = { "8 MB", "16 MB", "32 MB", "64 MB" };
    static const char *disk_labels[NDISK] = { "SCSI disk 0", "SCSI disk 1", "CD-ROM" };
    static const char *scsi_labels[8] = { "the file below", "Z3660 SCSI ID 0", "Z3660 SCSI ID 1", "Z3660 SCSI ID 2",
                                          "Z3660 SCSI ID 3", "Z3660 SCSI ID 4", "Z3660 SCSI ID 5", "Z3660 SCSI ID 6" };
    Widget form, last, row, sep;
    XColor black;
    Pixmap p;
    char none = 0;
    int i;

    signal(SIGPIPE, SIG_IGN);
    top = XtVaAppInitialize(&app, "Amixnext", NULL, 0, &argc, argv, NULL, XmNtitle, "NeXT", NULL);
    form = XtVaCreateManagedWidget("form", xmFormWidgetClass, top, NULL);
    folders_make();

    mach_menu = option_menu(form, "machine", "Machine", mach_labels, 4, mach_btn, mach_cb);
    XtVaSetValues(mach_menu, XmNtopAttachment, XmATTACH_FORM, XmNtopOffset, 8,
                  XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 8, NULL);
    XtManageChild(mach_menu);
    mem_menu = option_menu(form, "memory", "Memory", mem_labels, 4, mem_btn, mem_cb);
    XtVaSetValues(mem_menu, XmNtopAttachment, XmATTACH_OPPOSITE_WIDGET, XmNtopWidget, mach_menu,
                  XmNleftAttachment, XmATTACH_WIDGET, XmNleftWidget, mach_menu, XmNleftOffset, 12, NULL);
    XtManageChild(mem_menu);

    scsi_menu = option_menu(form, "scsiid", "SCSI disk 0 from", scsi_labels, 8, scsi_btn, scsi_cb);
    XtVaSetValues(scsi_menu, XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, mach_menu, XmNtopOffset, 4,
                  XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 8, NULL);
    XtManageChild(scsi_menu);
    tf_rom = file_row(form, scsi_menu, "ROM", D_ROM);
    last = tf_rom;
    for (i = 0; i < NDISK; i++) {
        tf_disk[i] = file_row(form, last, disk_labels[i], D_DISK);
        last = tf_disk[i];
    }

    row = XtVaCreateManagedWidget("options", xmRowColumnWidgetClass, form, XmNorientation, XmHORIZONTAL,
        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, last, XmNtopOffset, 8,
        XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 8, NULL);
    tg_color = XtVaCreateManagedWidget("Colour", xmToggleButtonWidgetClass, row, XmNset, True, NULL);
    tg_ro = XtVaCreateManagedWidget("Write-protect disks", xmToggleButtonWidgetClass, row, NULL);

    sep = XtVaCreateManagedWidget("sep", xmSeparatorWidgetClass, form,
        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, row, XmNtopOffset, 6,
        XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM, NULL);
    row = XtVaCreateManagedWidget("buttons", xmRowColumnWidgetClass, form, XmNorientation, XmHORIZONTAL,
        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, sep, XmNtopOffset, 6,
        XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 8, NULL);
    b_start = XtVaCreateManagedWidget("Start", xmPushButtonWidgetClass, row, NULL);
    b_stop = XtVaCreateManagedWidget("Stop", xmPushButtonWidgetClass, row, XmNsensitive, False, NULL);
    b_reset = XtVaCreateManagedWidget("Reset", xmPushButtonWidgetClass, row, XmNsensitive, False, NULL);
    b_power = XtVaCreateManagedWidget("Power key", xmPushButtonWidgetClass, row, XmNsensitive, False, NULL);
    last = XtVaCreateManagedWidget("Quit", xmPushButtonWidgetClass, row, NULL);
    XtAddCallback(b_start, XmNactivateCallback, start, NULL);
    XtAddCallback(b_stop, XmNactivateCallback, stop, NULL);
    XtAddCallback(b_reset, XmNactivateCallback, reset, NULL);
    XtAddCallback(b_power, XmNactivateCallback, power, NULL);
    XtAddCallback(last, XmNactivateCallback, quit, NULL);
    status = XtVaCreateManagedWidget("Choose a ROM and a disk, then Start.", xmLabelWidgetClass, form,
        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, row, XmNtopOffset, 6,
        XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 8, XmNbottomAttachment, XmATTACH_FORM,
        XmNbottomOffset, 8, XmNalignment, XmALIGNMENT_BEGINNING, NULL);

    /* the NeXT's window: black, the overlay lies over it */
    emu_shell = XtVaCreatePopupShell("NeXT", topLevelShellWidgetClass, top, XmNtitle, "NeXT",
                                     XmNallowShellResize, True, NULL);
    emu_area = XtVaCreateManagedWidget("screen", xmDrawingAreaWidgetClass, emu_shell,
        XmNwidth, PIC_W, XmNheight, PIC_H, XmNbackground, BlackPixelOfScreen(XtScreen(top)),
        XmNtraversalOn, True, NULL);
    XtAddEventHandler(emu_area, KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask |
                      PointerMotionMask, False, area_event, NULL);
    XtAddEventHandler(emu_shell, StructureNotifyMask, False, shell_event, NULL);

    settings_load();
    XtVaSetValues(mach_menu, XmNmenuHistory, mach_btn[machine], NULL);
    XtVaSetValues(mem_menu, XmNmenuHistory, mem_btn[mem], NULL);
    XtVaSetValues(scsi_menu, XmNmenuHistory, scsi_btn[scsi_id + 1], NULL);
    XtSetSensitive(tf_disk[0], scsi_id < 0);
    XtRealizeWidget(top);
    if (take_files(argc, argv))
        XtAppAddTimeOut(app, 500, autostart, NULL);
    p = XCreateBitmapFromData(XtDisplay(top), XtWindow(top), &none, 1, 1);
    black.red = black.green = black.blue = 0;
    blank = XCreatePixmapCursor(XtDisplay(top), p, p, &black, &black, 0, 0);
    XtAppMainLoop(app);
    return 0;
}
