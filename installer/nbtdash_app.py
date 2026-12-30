# SPDX-License-Identifier: GPL-3.0-only
"""NBT Dash Installer: a window app around the same steps as the terminal installer (nbtdash.py), for either app of
this repository: a tab each for NBT Dash and NBT HUD, and every button acts on the app of the open tab only.

A release's NBT-Dash-Installer .exe is this program with Python, paramiko and both builds inside
(installer/build_release.py); it keeps backups and logs in the folder "NBT Dash" in your home folder.

Without the .exe, start it with start-windows.cmd, start-macos.command, or: python installer/nbtdash_app.py
Needs Python 3.8+ with Tk (included in the python.org installers for Windows and macOS). For signing in with a
password it uses paramiko (the app offers to install it); with an SSH key set up, the system's ssh is enough.

Every change asks first in a dialog, as the terminal asks for YES. Read-back check, arming last and the
two-step uninstall are the terminal installer's own code.
"""
import contextlib
import json
import os
import queue
import subprocess
import sys
import sysconfig
import threading
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nbtdash  # noqa: E402

SETTINGS = Path.home() / ".nbtdash-installer.json"
STATE_TEXT = {
    "absent": "Not installed",
    "active": "Installed and switched on",
    "disabled": "Installed, switched off",
    "incomplete": "Installation incomplete or changed",
    "uninstalling": "Uninstall waiting for an iDrive restart",
    "pending": "Uninstall waiting for an iDrive restart",
    "removed": "Not installed",
    "kept": "Removed; the folder kept files that are not the app's",
    "hud-on": "HUD rpm switched on",
    "hud-off": "HUD rpm switched off",
    "rebooting": "The head unit is rebooting",
}


class Writer:
    """file-like: sends every line to a callback (the log pane)"""

    def __init__(self, emit):
        self.emit = emit
        self.buf = ""

    def write(self, text):
        self.buf += text
        while "\n" in self.buf:
            line, self.buf = self.buf.split("\n", 1)
            self.emit(line)
        return len(text)

    def flush(self):
        if self.buf:
            self.emit(self.buf)
            self.buf = ""


class Controller:
    """the app's logic without Tk, so it can be tested: runs one action at a time on a worker thread"""

    def __init__(self, emit, ask, done, make_car=None):
        self.emit, self.ask, self.done = emit, ask, done
        self.make_car = make_car or self._ssh_car
        self.busy = False
        self.settings = {"ip": nbtdash.DEFAULT_IP, "port": "", "user": "root", "app": nbtdash.NBT_DASH.key,
                         "payload": str(nbtdash.NBT_DASH.payload), "backups": str(nbtdash.data_folder() / "backups")}

    def app(self):
        return nbtdash.APPS.get(self.settings.get("app"), nbtdash.NBT_DASH)

    def pick(self, key):
        """another app: its own build folder, unless a folder of your own was chosen"""
        defaults = {str(a.payload) for a in nbtdash.APPS.values()}
        self.settings["app"] = key if key in nbtdash.APPS else nbtdash.NBT_DASH.key
        if self.settings["payload"] in defaults:
            self.settings["payload"] = str(self.app().payload)

    def built_in(self):
        """a release that will install the build it carries, not a folder of your own"""
        return nbtdash.packaged() and self.settings["payload"] == str(self.app().payload)

    def build_text(self):
        """what the window shows as the build to install: never the .exe's temporary folder"""
        return f"Built in: {self.app().title} {nbtdash.version()}" if self.built_in() else self.settings["payload"]

    @staticmethod
    def _ssh_car(s, password):
        port = int(s["port"]) if str(s["port"]).strip() else None
        return nbtdash.Car(nbtdash.SshTransport(s["ip"], port, s["user"], password=password or None, batch=True),
                           nbtdash.Layout(app=nbtdash.APPS.get(s.get("app"), nbtdash.NBT_DASH)))

    def start(self, action, password="", wait=False, remember=False):
        if self.busy:
            return False
        self.busy = True
        t = threading.Thread(target=self._run, args=(action, dict(self.settings), password, remember), daemon=True)
        t.start()
        if wait:
            t.join()
        return True

    def _run(self, action, settings, password, remember=False):
        """settings: a copy made at the start, so nothing picked in the window meanwhile changes a running action"""
        result, error = None, None
        writer = Writer(self.emit)
        car = None
        nbtdash.ASK = self.ask
        try:
            with contextlib.redirect_stdout(writer):
                if action == "install":
                    nbtdash.load_payload(settings["payload"])   # no build: stop before connecting
                # a reboot without a password goes through the car's gateway, as valinet's installer does it: no SSH
                if action != "reboot" or nbtdash.can_sign_in(password):
                    title = nbtdash.APPS.get(settings["app"], nbtdash.NBT_DASH).title
                    print(f"{title}: connecting to {settings['user']}@{settings['ip']} ...")
                    car = self.make_car(settings, password)
                    # signed in: remember the password on this computer, or forget it when the box is unticked
                    if remember and password:
                        nbtdash.remember_password(password)
                    elif not remember:
                        nbtdash.forget_password()
                if action == "reboot":
                    result = nbtdash.reboot(car, settings["ip"], assume=False)
                else:
                    result = nbtdash.perform(action, car, settings["payload"], settings["backups"], assume=False)
        except nbtdash.Stop as e:
            error = str(e)
        except Exception as e:  # noqa: BLE001 - shown to the user instead of a silent crash
            error = f"{type(e).__name__}: {e}"
        finally:
            writer.flush()
            nbtdash.ASK = None
            if car:
                try:
                    car.t.close()
                except Exception:  # noqa: BLE001
                    pass
            self.busy = False
        if error:
            for line in ("STOPPED: " + error).splitlines():
                self.emit(line)
        self.done(action, result, error)


FOLDERS = ("payload", "backups")


def load_settings(controller):
    """a release always starts with its own builds: a remembered folder could be an older build, or the .exe's
    temporary folder of an earlier run"""
    skip = FOLDERS if nbtdash.packaged() else ()
    try:
        saved = json.loads(SETTINGS.read_text())
        controller.settings.update({k: str(v) for k, v in saved.items() if k in controller.settings and k not in skip})
    except (OSError, ValueError, AttributeError):
        pass
    if nbtdash.packaged():
        controller.settings["payload"] = str(controller.app().payload)


def save_settings(controller):
    try:   # never the password
        skip = FOLDERS if nbtdash.packaged() else ()
        SETTINGS.write_text(json.dumps({k: v for k, v in controller.settings.items() if k not in skip}, indent=1))
    except OSError:
        pass


def has_paramiko():
    try:
        import paramiko  # noqa: F401
        return True
    except ImportError:
        return False


def pip_install(run=subprocess.run):
    """installs paramiko; returns the lines for the log. In a virtual environment into it, else for this user; a Python
    that the system manages (PEP 668) is left alone"""
    venv = sys.prefix != sys.base_prefix
    if not venv and os.path.exists(os.path.join(sysconfig.get_path("stdlib") or "", "EXTERNALLY-MANAGED")):
        return ["This Python is managed by the system, so pip may not install into it. Use a virtual environment "
                "(python3 -m venv), the system's paramiko package, or an SSH key."]
    command = [sys.executable, "-m", "pip", "install"] + ([] if venv else ["--user"]) + ["paramiko>=3.4,<4"]
    hidden = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}
    try:
        p = run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                errors="replace", **hidden)
    except Exception as e:  # noqa: BLE001 - whatever happens, the buttons must come back
        return [f"pip failed: {e}"]
    last = p.stdout.strip().splitlines()[-1:]
    return last + ["paramiko installed: restart this app." if p.returncode == 0 else "pip failed; see above."]


def self_check(report):
    """is this release whole? For the build (installer/build_release.py): the .exe has no console, so the answer
    goes to a file. Connects to nothing"""
    import faulttexts
    import gateway_reset  # noqa: F401 - the reboot without SSH imports it only then
    lines, ok = [f"version {nbtdash.version()}"], True
    for app in nbtdash.APPS.values():
        try:
            lines.append(f"{app.key}: {len(nbtdash.load_payload(app.payload))} files")
        except Exception as e:  # noqa: BLE001 - every problem belongs in the report
            ok = False
            lines.append(f"{app.key}: {e}")
    texts = len(faulttexts.load_texts())
    lines.append(f"fault texts: {texts}")
    lines.append(f"paramiko: {'yes' if has_paramiko() else 'MISSING'}")
    ok = ok and texts > 0 and has_paramiko()
    lines.append("ok" if ok else "NOT OK")
    Path(report).write_text("\n".join(lines) + "\n", encoding="utf-8")
    return 0 if ok else 1


# the window's colours
PAGE, CARD, LINE = "#f3f5f9", "#ffffff", "#e2e8f0"
INK, MUTED, FAINT = "#0f172a", "#64748b", "#94a3b8"
BAND, BAND_HOVER, BAND_INK = "#0f172a", "#1e293b", "#cbd5e1"
ACCENT, ACCENT_HOVER, ACCENT_DOWN = "#2563eb", "#1d4ed8", "#1e40af"
DANGER, DANGER_SOFT = "#b91c1c", "#fef2f2"
GOOD = ("#dcfce7", "#166534")      # the state's pill: background, text
WARN = ("#fef3c7", "#92400e")
PLAIN = ("#e2e8f0", "#334155")
STATE_COLOURS = {**{STATE_TEXT[k]: GOOD for k in ("active", "hud-on")}, "Head unit ready": GOOD,
                 **{STATE_TEXT[k]: WARN for k in ("disabled", "incomplete", "uninstalling", "pending", "kept",
                                                  "rebooting")}}
ABOUT = {nbtdash.NBT_DASH.key: "Dashboard and fault codes.",
         nbtdash.NBT_HUD.key: "Engine speed in the head-up display."}


def make_style(root):
    """the look only: fonts and ttk styles. Returns the fonts the plain Tk widgets use too"""
    from tkinter import font, ttk
    if sys.platform == "win32":
        family, mono = "Segoe UI", "Consolas"
    else:
        family = font.nametofont("TkDefaultFont").actual("family")
        mono = font.nametofont("TkFixedFont").actual("family")
    fonts = {"text": (family, 10), "small": (family, 9), "head": (family, 9, "bold"), "bold": (family, 10, "bold"),
             "title": (family, 17, "bold"), "mono": (mono, 10), "mono-bold": (mono, 10, "bold")}
    root.configure(background=PAGE)
    st = ttk.Style(root)
    st.theme_use("clam")          # the one built-in theme that takes colours, the same on every system
    st.configure(".", background=CARD, foreground=INK, font=fonts["text"], focuscolor=ACCENT)

    def flat(name, bg, fg, border, hover, down, **more):
        st.configure(name, background=bg, foreground=fg, bordercolor=border, lightcolor=bg, darkcolor=bg,
                     relief="solid", borderwidth=1, padding=(11, 6), width=0, anchor="center", **more)
        looks = [("disabled", "#f1f5f9"), ("pressed", down), ("active", hover)]
        st.map(name, background=looks, lightcolor=looks, darkcolor=looks,
               foreground=[("disabled", FAINT)], bordercolor=[("disabled", LINE), ("focus", ACCENT)])

    flat("TButton", CARD, INK, "#cbd5e1", "#eef2ff", "#e0e7ff")
    flat("Primary.TButton", ACCENT, "#ffffff", ACCENT, ACCENT_HOVER, ACCENT_DOWN, font=fonts["bold"])
    flat("Danger.TButton", CARD, DANGER, "#fecaca", DANGER_SOFT, "#fee2e2")

    st.configure("TEntry", fieldbackground=CARD, bordercolor="#cbd5e1", lightcolor=CARD, darkcolor=CARD,
                 padding=(8, 5))
    st.map("TEntry", bordercolor=[("focus", ACCENT)], lightcolor=[("focus", ACCENT)],
           fieldbackground=[("readonly", "#f8fafc")])

    # the tabs: radio buttons without their dot, the open one in the page's colour
    st.layout("Tab.TRadiobutton", [("Radiobutton.padding", {"sticky": "nswe", "children": [
        ("Radiobutton.focus", {"sticky": "nswe", "children": [("Radiobutton.label", {"sticky": "nswe"})]})]})])
    st.configure("Tab.TRadiobutton", background=BAND, foreground=BAND_INK, font=(family, 11, "bold"),
                 padding=(24, 9), focuscolor=FAINT, anchor="center")
    st.map("Tab.TRadiobutton", background=[("selected", PAGE), ("active", BAND_HOVER)],
           foreground=[("selected", INK), ("active", "#ffffff")], focuscolor=[("selected", ACCENT)])

    st.configure("Busy.Horizontal.TProgressbar", background=ACCENT, troughcolor=LINE, bordercolor=LINE,
                 lightcolor=ACCENT, darkcolor=ACCENT, thickness=5)
    st.configure("Log.Vertical.TScrollbar", background="#334155", troughcolor=BAND, bordercolor=BAND,
                 lightcolor="#334155", darkcolor="#334155", arrowcolor=BAND_INK, gripcount=0, arrowsize=13)
    st.map("Log.Vertical.TScrollbar", background=[("active", "#475569")])
    return fonts


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--self-check":
        return self_check(sys.argv[2])
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk

    root = tk.Tk()
    root.title("NBT Dash and NBT HUD Installer" + (" " + nbtdash.version() if nbtdash.packaged() else ""))
    root.minsize(760, 560)
    fonts = make_style(root)
    events = queue.Queue()

    def emit(line):
        events.put(("log", line))

    def ask(question):
        answer = queue.Queue()
        events.put(("ask", question, answer))
        return answer.get()

    def done(action, result, error):
        events.put(("done", action, result, error))

    ctl = Controller(emit, ask, done)
    load_settings(ctl)

    def label(parent, text="", font="text", fg=INK, bg=CARD, **more):
        return tk.Label(parent, text=text, font=fonts[font], fg=fg, bg=bg, bd=0, **more)

    def card(title=None):
        box = tk.Frame(page, bg=CARD, highlightthickness=1, highlightbackground=LINE, highlightcolor=LINE)
        box.pack(fill="x", pady=(0, 10))
        inner = tk.Frame(box, bg=CARD)
        inner.pack(fill="x", padx=14, pady=(9, 11))
        if title:
            label(inner, title.upper(), "head", MUTED).pack(anchor="w", pady=(0, 5))
        return inner

    # which app: a tab each, and every button below acts on the open one only
    band = tk.Frame(root, bg=BAND)
    band.pack(fill="x")
    top = tk.Frame(band, bg=BAND)
    top.pack(fill="x", padx=18, pady=(12, 8))
    label(top, "NBT Installer", "title", "#ffffff", BAND).pack(side="left")
    if nbtdash.packaged():
        label(top, "v" + nbtdash.version(), "small", FAINT, BAND).pack(side="right")
    tabs = tk.Frame(band, bg=BAND)
    tabs.pack(fill="x", padx=18)
    chosen = tk.StringVar(value=ctl.app().key)
    about = tk.StringVar()

    def picked():
        for key, var in fields.items():
            ctl.settings[key] = var.get().strip()
        ctl.pick(chosen.get())
        show_build()
        show_tab()
        state.set("Not checked yet")
        for b, only in app_buttons:
            b.configure(state="normal" if only in (None, ctl.app().key) else "disabled")
    tab_buttons = []
    for a in nbtdash.APPS.values():
        tab = ttk.Radiobutton(tabs, text=a.title, value=a.key, variable=chosen, command=picked,
                              style="Tab.TRadiobutton")
        tab.pack(side="left", padx=(0, 4))
        tab_buttons.append(tab)
    label(tabs, fg=FAINT, bg=BAND, textvariable=about, font="small").pack(side="left", padx=(14, 0))

    foot = label(root, "To switch an app off without a laptop: a USB stick with a file named disable_nbtdash.txt "
                       "(NBT Dash) or disable_nbthud.txt (NBT HUD). Never run shutdown on the head unit.",
                 "small", MUTED, PAGE, justify="left", anchor="w")
    foot.pack(side="bottom", fill="x", padx=18, pady=(6, 10))     # before the log: a small window keeps it
    foot.bind("<Configure>", lambda e: foot.configure(wraplength=e.width - 4))

    page = tk.Frame(root, bg=PAGE)
    page.pack(fill="both", expand=True, padx=18, pady=(12, 0))

    # connection
    conn = card("Head unit (ENET cable)")
    grid = tk.Frame(conn, bg=CARD)
    grid.pack(fill="x")
    fields = {}
    for col, (key, text, width) in enumerate((("ip", "Address", 16), ("port", "Port (empty: 22, then 31)", 6),
                                              ("user", "User", 8))):
        label(grid, text, "small", MUTED).grid(row=0, column=col, sticky="w", padx=(0, 10))
        var = tk.StringVar(value=ctl.settings[key])
        ttk.Entry(grid, textvariable=var, width=width, font=fonts["text"]).grid(row=1, column=col, sticky="we",
                                                                                padx=(0, 10))
        fields[key] = var
    label(grid, "Password", "small", MUTED).grid(row=0, column=3, sticky="w")
    password = tk.StringVar(value=nbtdash.saved_password() or "")
    ttk.Entry(grid, textvariable=password, show="•", width=14, font=fonts["text"]).grid(row=1, column=3,
                                                                                        sticky="we")
    remember = tk.BooleanVar(value=nbtdash.saved_password() is not None)   # off until you choose to keep one
    tk.Checkbutton(grid, text="Remember on this computer", variable=remember, font=fonts["small"], bg=CARD,
                   fg=INK, activebackground=CARD, activeforeground=INK, selectcolor=CARD, bd=0,
                   highlightthickness=1, highlightbackground=CARD, highlightcolor=ACCENT).grid(
        row=2, column=3, sticky="w", pady=(3, 0))
    for col, weight in enumerate((3, 3, 2, 3)):
        grid.columnconfigure(col, weight=weight)

    build = card("Build to install")
    line = tk.Frame(build, bg=CARD)
    line.pack(fill="x")
    fields["payload"] = tk.StringVar(value=ctl.settings["payload"])
    shown = tk.StringVar()   # a release: "Built in: ...", or the folder you chose; not for typing in
    if nbtdash.packaged():
        ttk.Entry(line, textvariable=shown, state="readonly", font=fonts["text"]).pack(side="left", fill="x",
                                                                                       expand=True)
    else:
        ttk.Entry(line, textvariable=fields["payload"], font=fonts["text"]).pack(side="left", fill="x", expand=True)

    def show_build():
        fields["payload"].set(ctl.settings["payload"])
        shown.set(ctl.build_text())
        own.configure(state="disabled" if ctl.built_in() else "normal")

    def browse():
        start = None if ctl.built_in() else fields["payload"].get()
        folder = filedialog.askdirectory(title="Folder with payload.json", initialdir=start)
        if folder:
            ctl.settings["payload"] = folder
            show_build()

    def use_own():
        ctl.settings["payload"] = str(ctl.app().payload)
        show_build()
    ttk.Button(line, text="Choose…", command=browse).pack(side="left", padx=(8, 0))
    own = ttk.Button(line, text="Use built-in", command=use_own)
    if nbtdash.packaged():
        own.pack(side="left", padx=(6, 0))
    show_build()
    fields["backups"] = tk.StringVar(value=ctl.settings["backups"])

    # state and buttons
    state = tk.StringVar(value="Not checked yet")
    actions = card()
    head = tk.Frame(actions, bg=CARD)
    head.pack(fill="x", pady=(0, 9))
    label(head, "STATE", "head", MUTED).pack(side="left")
    pill = label(head, font="bold", textvariable=state, padx=12, pady=3)
    pill.pack(side="left", padx=10)
    progress = ttk.Progressbar(head, mode="indeterminate", length=140, style="Busy.Horizontal.TProgressbar")

    def colour_state(*_):
        bg, fg = STATE_COLOURS.get(state.get(), PLAIN)
        pill.configure(bg=bg, fg=fg)
    state.trace_add("write", colour_state)
    colour_state()

    widgets = []
    app_buttons = []   # (button, the app it is for, or None for both)
    # two rows: the app's own buttons, then the ones for preparing a build, a first read and the HUD switch
    rows = ((("Check", "check"), ("Status", "status"), ("Install", "install"), ("Switch off", "disable"),
             ("Switch on", "enable"), ("Uninstall", "uninstall"), ("Show logs", "logs"), ("Save logs", "save-logs")),
            (("Backup", "backup"), ("Get build libraries", "libs"), ("First read (no install)", "probe"),
             ("Fault codes", "faults"), ("HUD rpm on", "hud-on"), ("HUD rpm off", "hud-off"),
             ("Reboot head unit", "reboot")))
    looks = {"install": "Primary.TButton", "uninstall": "Danger.TButton", "reboot": "Danger.TButton"}
    for row in rows:
        buttons = tk.Frame(actions, bg=CARD)
        buttons.pack(fill="x", pady=(0 if row is rows[0] else 7, 0))
        for column, (text, action) in enumerate(row):
            b = ttk.Button(buttons, text=text, command=lambda a=action: run(a), style=looks.get(action, "TButton"))
            b.grid(row=0, column=column, padx=(0, 6))
            widgets.append(b)
            only = (nbtdash.NBT_DASH.key if action in nbtdash.DASH_ONLY else
                    nbtdash.NBT_HUD.key if action in nbtdash.HUD_ONLY else None)
            app_buttons.append((b, only))

    def show_tab():
        """the open tab: its description, and only the buttons that work for its app"""
        about.set(ABOUT.get(ctl.app().key, ""))
        for b, only in app_buttons:
            if only in (None, ctl.app().key):
                b.grid()
            else:
                b.grid_remove()
    show_tab()

    console = tk.Frame(page, bg=BAND)
    console.pack(fill="both", expand=True)
    log = tk.Text(console, height=11, width=118, state="disabled", wrap="word", font=fonts["mono"], bg=BAND,
                  fg="#e2e8f0", bd=0, highlightthickness=0, padx=12, pady=8, selectbackground=ACCENT,
                  selectforeground="#ffffff", inactiveselectbackground="#334155")
    scroll = ttk.Scrollbar(console, orient="vertical", command=log.yview, style="Log.Vertical.TScrollbar")
    log.configure(yscrollcommand=scroll.set)
    scroll.pack(side="right", fill="y")
    log.pack(side="left", fill="both", expand=True)
    log.tag_configure("stopped", foreground="#fca5a5", font=fonts["mono-bold"])
    log.tag_configure("action", foreground="#93c5fd", font=fonts["mono-bold"])

    def add(line):
        tag = "stopped" if line.startswith("STOPPED:") else "action" if line.startswith("=== ") else ()
        log.configure(state="normal")
        log.insert("end", line + "\n", tag)
        log.see("end")
        log.configure(state="disabled")

    def set_busy(on):
        for tab in tab_buttons:      # an action and its result belong to the tab it was started on
            tab.configure(state="disabled" if on else "normal")
        for b, only in app_buttons:
            b.configure(state="disabled" if on or only not in (None, ctl.app().key) else "normal")
        root.configure(cursor="watch" if on else "")
        if on:
            progress.pack(side="right")
            progress.start(12)
        else:
            progress.stop()
            progress.pack_forget()

    def run(action):
        for key, var in fields.items():
            ctl.settings[key] = var.get().strip()
        ctl.settings["app"] = chosen.get()
        save_settings(ctl)
        if ctl.start(action, password.get(), remember=remember.get()):
            add("")
            add(f"=== {action} ===")
            set_busy(True)

    def pump():
        try:
            while True:
                ev = events.get_nowait()
                if ev[0] == "log":
                    add(ev[1])
                elif ev[0] == "ask":
                    ev[2].put(messagebox.askyesno(ctl.app().title + " Installer", ev[1] + "\n\nContinue?", icon="warning",
                                                  default="no", parent=root))
                elif ev[0] == "pip":
                    for line in ev[1]:
                        add(line)
                    set_busy(False)
                elif ev[0] == "done":
                    _, action, result, error = ev
                    set_busy(False)
                    if isinstance(result, str) and result in STATE_TEXT:
                        state.set(STATE_TEXT[result])
                    elif action == "check" and result == [] and not error:
                        state.set("Head unit ready")
                    if error:
                        messagebox.showerror("NBT Dash Installer", error.splitlines()[0], parent=root)
        except queue.Empty:
            pass
        root.after(80, pump)

    install_paramiko = False
    if os.environ.get("NBTDASH_SMOKE"):          # the PC test: open, draw, close
        root.after(int(os.environ.get("NBTDASH_SMOKE_MS", "1500")), root.destroy)
    elif not has_paramiko() and not getattr(sys, "frozen", False):   # the .exe has it inside, and no pip
        add("paramiko is not installed. Without it the app can only sign in with an SSH key.")
        if messagebox.askyesno("NBT Dash Installer", "To sign in to the head unit with a password, this app needs the "
                               "Python package paramiko.\n\nInstall it now with pip (for your user only)?", parent=root):
            add("Installing paramiko ...")
            install_paramiko = True
    add("Pick the app, connect the ENET cable, switch the ignition on, then press Check.")
    if nbtdash.packaged():
        add(f"Version {nbtdash.version()}. Backups, first reads and fault records go to {nbtdash.data_folder()}")
    set_busy(install_paramiko)   # no action while pip runs; the window stays alive
    if install_paramiko:
        threading.Thread(target=lambda: events.put(("pip", pip_install())), daemon=True).start()
    root.after(80, pump)
    root.mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
