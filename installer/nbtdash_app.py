# SPDX-License-Identifier: GPL-3.0-only
"""NBT Dash Installer: a window app around the same steps as the terminal installer (nbtdash.py), for either app of
this repository: pick NBT Dash or NBT HUD at the top, and every button acts on that one only.

A release's NBT-Dash-Installer .exe is this program with Python, paramiko and both builds inside
(installer/build_release.py); it keeps backups and logs in the folder "NBT Dash" in your home folder.

Without the .exe, start it with start-windows.cmd, start-macos.command, or: python installer/nbtdash_app.py
Needs Python 3.8+ with Tk (included in the python.org installers for Windows and macOS). For signing in with a
password it uses paramiko (the app offers to install it); with an SSH key set up, the system's ssh is enough.

Every change asks first in a dialog, as the terminal asks for YES. Backup, read-back check, arming last and the
two-step uninstall are the terminal installer's own code.
"""
import contextlib
import json
import os
import queue
import subprocess
import sys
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

    def _ssh_car(self, s, password):
        port = int(s["port"]) if str(s["port"]).strip() else None
        return nbtdash.Car(nbtdash.SshTransport(s["ip"], port, s["user"], password=password or None, batch=True),
                           nbtdash.Layout(app=self.app()))

    def start(self, action, password="", wait=False, remember=False):
        if self.busy:
            return False
        self.busy = True
        t = threading.Thread(target=self._run, args=(action, password, remember), daemon=True)
        t.start()
        if wait:
            t.join()
        return True

    def _run(self, action, password, remember=False):
        result, error = None, None
        writer = Writer(self.emit)
        car = None
        nbtdash.ASK = self.ask
        try:
            with contextlib.redirect_stdout(writer):
                if action == "install":
                    nbtdash.load_payload(self.settings["payload"])   # no build: stop before connecting
                # a reboot without a password goes through the car's gateway, as valinet's installer does it: no SSH
                if action != "reboot" or nbtdash.can_sign_in(password):
                    print(f"{self.app().title}: connecting to {self.settings['user']}@{self.settings['ip']} ...")
                    car = self.make_car(self.settings, password)
                    # signed in: remember the password on this computer, or forget it when the box is unticked
                    if remember and password:
                        nbtdash.remember_password(password)
                    elif not remember:
                        nbtdash.forget_password()
                if action == "reboot":
                    result = nbtdash.reboot(car, self.settings["ip"], assume=False)
                else:
                    result = nbtdash.perform(action, car, self.settings["payload"], self.settings["backups"], assume=False)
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


def self_check(report):
    """is this release whole? For the build (installer/build_release.py): the .exe has no console, so the answer
    goes to a file. Connects to nothing"""
    import faulttexts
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


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--self-check":
        return self_check(sys.argv[2])
    import tkinter as tk
    from tkinter import filedialog, messagebox, scrolledtext, ttk

    root = tk.Tk()
    root.title("NBT Dash and NBT HUD Installer" + (" " + nbtdash.version() if nbtdash.packaged() else ""))
    root.minsize(760, 560)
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

    # which app: every button below acts on this one only
    pick = ttk.LabelFrame(root, text="App", padding=8)
    pick.pack(fill="x", padx=10, pady=(10, 4))
    chosen = tk.StringVar(value=ctl.app().key)

    def picked():
        for key, var in fields.items():
            ctl.settings[key] = var.get().strip()
        ctl.pick(chosen.get())
        show_build()
        state.set("Not checked yet")
        for b, only in app_buttons:
            b.configure(state="normal" if only in (None, ctl.app().key) else "disabled")
    for a in nbtdash.APPS.values():
        ttk.Radiobutton(pick, text=a.title, value=a.key, variable=chosen, command=picked).pack(side="left", padx=(0, 16))
    ttk.Label(pick, text="NBT Dash: dashboard and fault codes.  NBT HUD: engine speed in the head-up display.",
              foreground="#666").pack(side="left")

    # connection
    conn = ttk.LabelFrame(root, text="Head unit (ENET cable)", padding=8)
    conn.pack(fill="x", padx=10, pady=4)
    fields = {}
    for col, (key, label, width) in enumerate((("ip", "Address", 16), ("port", "Port (empty: 22, then 31)", 6),
                                               ("user", "User", 8))):
        ttk.Label(conn, text=label).grid(row=0, column=col, sticky="w", padx=(0, 6))
        var = tk.StringVar(value=ctl.settings[key])
        ttk.Entry(conn, textvariable=var, width=width).grid(row=1, column=col, sticky="we", padx=(0, 10))
        fields[key] = var
    ttk.Label(conn, text="Password").grid(row=0, column=3, sticky="w")
    password = tk.StringVar(value=nbtdash.saved_password() or "")
    ttk.Entry(conn, textvariable=password, show="•", width=14).grid(row=1, column=3, sticky="we")
    remember = tk.BooleanVar(value=nbtdash.saved_password() is not None)   # off until you choose to keep one
    ttk.Checkbutton(conn, text="Remember on this computer", variable=remember).grid(row=2, column=3, sticky="w")

    build = ttk.LabelFrame(root, text="Build to install", padding=8)
    build.pack(fill="x", padx=10, pady=4)
    fields["payload"] = tk.StringVar(value=ctl.settings["payload"])
    shown = tk.StringVar()   # a release: "Built in: ...", or the folder you chose; not for typing in
    if nbtdash.packaged():
        ttk.Entry(build, textvariable=shown, state="readonly").pack(side="left", fill="x", expand=True)
    else:
        ttk.Entry(build, textvariable=fields["payload"]).pack(side="left", fill="x", expand=True)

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
    ttk.Button(build, text="Choose…", command=browse).pack(side="left", padx=(6, 0))
    own = ttk.Button(build, text="Use built-in", command=use_own)
    if nbtdash.packaged():
        own.pack(side="left", padx=(6, 0))
    show_build()
    fields["backups"] = tk.StringVar(value=ctl.settings["backups"])

    # state and buttons
    state = tk.StringVar(value="Not checked yet")
    top = ttk.Frame(root, padding=(10, 4))
    top.pack(fill="x")
    ttk.Label(top, text="State:").pack(side="left")
    ttk.Label(top, textvariable=state, font=("TkDefaultFont", 11, "bold")).pack(side="left", padx=6)

    widgets = []
    app_buttons = []   # (button, the app it is for, or None for both)
    # two rows: the app's own buttons, then the ones for preparing a build, a first read and the HUD switch
    rows = ((("Check", "check"), ("Status", "status"), ("Install", "install"), ("Switch off", "disable"),
             ("Switch on", "enable"), ("Uninstall", "uninstall"), ("Show logs", "logs"), ("Save logs", "save-logs")),
            (("Backup", "backup"), ("Get build libraries", "libs"), ("First read (no install)", "probe"),
             ("Fault codes", "faults"), ("HUD rpm on", "hud-on"), ("HUD rpm off", "hud-off"),
             ("Reboot head unit", "reboot")))
    for row in rows:
        buttons = ttk.Frame(root, padding=(10, 2))
        buttons.pack(fill="x")
        for label, action in row:
            b = ttk.Button(buttons, text=label, command=lambda a=action: run(a))
            b.pack(side="left", padx=(0, 6))
            widgets.append(b)
            only = (nbtdash.NBT_DASH.key if action in nbtdash.DASH_ONLY else
                    nbtdash.NBT_HUD.key if action in nbtdash.HUD_ONLY else None)
            app_buttons.append((b, only))

    log = scrolledtext.ScrolledText(root, height=18, state="disabled", wrap="word", font=("TkFixedFont", 10))
    log.pack(fill="both", expand=True, padx=10, pady=(4, 4))

    foot = ttk.Frame(root, padding=(10, 0, 10, 10))
    foot.pack(fill="x")
    ttk.Label(foot, text="To switch an app off without a laptop: a USB stick with a file named disable_nbtdash.txt "
                         "(NBT Dash) or disable_nbthud.txt (NBT HUD). Never run shutdown on the head unit.",
              foreground="#666").pack(side="left")

    def add(line):
        log.configure(state="normal")
        log.insert("end", line + "\n")
        log.see("end")
        log.configure(state="disabled")

    def set_busy(on):
        for b, only in app_buttons:
            b.configure(state="disabled" if on or only not in (None, ctl.app().key) else "normal")
        root.configure(cursor="watch" if on else "")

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

    if os.environ.get("NBTDASH_SMOKE"):          # the PC test: open, draw, close
        root.after(int(os.environ.get("NBTDASH_SMOKE_MS", "1500")), root.destroy)
    elif not has_paramiko() and not getattr(sys, "frozen", False):   # the .exe has it inside, and no pip
        add("paramiko is not installed. Without it the app can only sign in with an SSH key.")
        if messagebox.askyesno("NBT Dash Installer", "To sign in to the head unit with a password, this app needs the "
                               "Python package paramiko.\n\nInstall it now with pip (for your user only)?", parent=root):
            add("Installing paramiko ...")
            p = subprocess.run([sys.executable, "-m", "pip", "install", "--user", "paramiko>=3.4,<4"],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            add(p.stdout.strip().splitlines()[-1] if p.stdout.strip() else "")
            add("paramiko installed: restart this app." if p.returncode == 0 else "pip failed; see above.")
    add("Pick the app, connect the ENET cable, switch the ignition on, then press Check.")
    if nbtdash.packaged():
        add(f"Version {nbtdash.version()}. Backups, first reads and fault records go to {nbtdash.data_folder()}")
    set_busy(False)
    root.after(80, pump)
    root.mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
