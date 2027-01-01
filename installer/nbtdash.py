# SPDX-License-Identifier: GPL-3.0-only
"""NBT Dash installer: check, backup, install, status, disable, enable, uninstall and logs, over the head unit's
ENET cable and SSH, for either app of this repository: NBT Dash (the default) or NBT HUD (--app nbt-hud). Python 3.8+
only, no other packages needed (paramiko is used when it is installed, otherwise the system's ssh command).

usage: python installer/nbtdash.py {check,backup,libs,probe,install,status,disable,enable,uninstall,logs,save-logs,faults,hud-on,hud-off,reboot}
                                   [--app nbt-dash|nbt-hud] [--ip 169.254.199.99] [--port N] [--user root]
                                   [--payload DIR] [--libs DIR] [--remember] [--yes]

Each app is installed, switched and uninstalled on its own, in its own folder: one never touches the other's files.
"logs" shows the end of each of the picked app's logs; "save-logs" copies them whole to logs/<app>-<time>/ on this PC
(in a release: "NBT Dash/logs" in your home folder), with its status line and the names in its folder. Both only read.
The logs are in RAM, so a restart of the head unit empties them.
"hud-on" and "hud-off" (NBT HUD only) switch the engine speed in the head-up display on or off, as the page's
checkbox does; a fresh install of NBT HUD is off until then.
"reboot" restarts the head unit as valinet's nbt-aacp installer does: the app's nbt_reset over SSH, which asks the head
unit's own diagnostic server for a reset (UDS 11 01, hardReset); without a password, or while no nbt_reset is
installed, the same request from this PC through the car's gateway (gateway_reset.py).
       python installer/nbtdash.py faults --file faults/faults-<time>.txt
       python installer/nbtdash.py forget-password

"faults" reads the page's last fault scan from RAM (read only, nothing is sent to a control unit) and prints each code
with its description, which the head unit page does not show; a copy goes to faults/ on this PC.

"probe" is the first read in a car: the reader runs once, reads each value and the fault codes once (read only),
and the frame log comes back to probes/ on this PC; nothing is installed for it.
"libs" copies the two BMW libraries the build needs (docs/BUILD.md) from /opt/hmi/lib to local/hmi-libs on this PC;
it only reads on the head unit.
--remember keeps the password that signed in, on this computer only, in ~/.nbtdash/password (outside the repository,
readable only by you); later runs and the window app use it. "forget-password" deletes it.

What it does and why (lessons from the other NBT projects, docs/FINDINGS.md):
  - writes only inside its own folder, /var/opt/hmi/data/rw/Plugins/NbtDash; every command that writes or removes
    is checked against that folder first (myNBT's installer once ran rm -rf on "<slot>/." and "<slot>/.." in a car)
  - "backup" copies the whole Plugins folder to this PC, reading each file twice; only when you ask for it
  - uploads each file next to its place, reads it back, compares SHA-256, and only then moves it in
  - arms the app last: until "armed" exists the page starts nothing, so a broken upload never runs
  - refuses, before sending, any command that would change something outside the app's own places, holds "." or "..",
    a wildcard, a variable or a command substitution, runs a program it does not run itself (kill, slay, shutdown...)
    or uses a shell operator other than && ; and an upload's > (refused(), as nbt-aacp's installer)
  - refuses to install next to another plugin with the same name or connector id
  - uninstalls in two steps, with a restart between, because iDrive keeps the loaded library open (F10 installer)
  - never runs shutdown on the head unit (it can stay stuck until the battery is disconnected)
  - asks YES before every change
"""
import argparse
import datetime
import hashlib
import json
import os
import posixpath
import re
import shlex
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent   # in the one-file .exe: PyInstaller's temporary folder, deleted on exit
sys.path.insert(0, str(HERE))   # faulttexts next to this file

ROOT = HERE.parent
TITLE = "NBT Dash"
DEFAULT_IP = "169.254.199.99"


class Stop(Exception):
    pass


class Lost(Stop):
    """the head unit stopped answering during a command"""


# ---------------------------------------------------------------- a release or the repository

def packaged():
    """a release (the .exe or the Python zip, installer/build_release.py) carries the builds next to this file"""
    return (HERE / "payload").is_dir()


def data_folder():
    """where backups, probe logs and fault records go: the repository, or for a release a folder of its own in the
    user's home. Not Documents: OneDrive may upload it, and Windows may refuse an unsigned program to write there"""
    return Path.home() / "NBT Dash" if packaged() else ROOT


def version():
    try:
        return (HERE / "version.txt").read_text(encoding="ascii").strip() or "development"
    except OSError:
        return "development"


class App:
    """one app of this repository: its folder in Plugins, its RAM files and what the installer says about it"""

    def __init__(self, key, title, folder, ram, kill_file, logs, menu, own_files=(), extra=None, proofs=()):
        self.key, self.title, self.folder, self.ram = key, title, folder, ram
        self.kill_file = kill_file
        self.logs = logs                 # (title, name in /fs/ram3) for "logs" and "save-logs"
        self.menu = menu                 # where iDrive shows it
        self.own_files = tuple(own_files)   # files the app writes in its folder itself; kept on reinstall
        self.extra = extra or []         # lines for the end of an install
        self.proofs = tuple(proofs)      # the app's own proofs: removed on install, so a new build proves itself again

    @property
    def payload(self):
        return HERE / "payload" / self.key if packaged() else ROOT / "build" / self.key / "payload"


NBT_DASH = App("nbt-dash", "NBT Dash", "NbtDash", "nbtdash", "disable_nbtdash.txt",
               (("Page log", "-page.log"), ("Reader log", "-reader.log"), ("Reader output", "-reader.out")),
               "Vehicle information > NBT Dash", own_files=("settings",))
NBT_HUD = App("nbt-hud", "NBT HUD", "NbtHud", "nbthud", "disable_nbthud.txt",
              (("Page log", "-page.log"), ("Service log", ".log"), ("Navigation log", "-nav.log"), ("Lever log", "-lever.log"), ("Service output", ".out"),
               ("Status", "-status")),
              "Vehicle information > NBT HUD", own_files=("draw", "options", "bar-ack", "gear", "bar-rpm", "bar-4000", "cluster", "lever", "drawn-before"),
              extra=["The HUD rpm starts switched off. Switch it on with the checkbox on the NBT HUD page, or "
                     "'hud-on' here.",
                     "The first time it draws, keep the engine running for 2 minutes: a drawing that ends sooner (the "
                     "head unit going down, or the car switched off) switches the HUD rpm off again at the next start."],
              proofs=("draw-attempt", "draw-proven", "gear-attempt", "gear-proven", "dial-attempt", "dial-proven",
                      "sport-attempt", "sport-proven"))
APPS = {a.key: a for a in (NBT_DASH, NBT_HUD)}


class Layout:
    """the paths on the head unit; tests point them at a temporary folder"""

    def __init__(self, root="", app=NBT_DASH):
        self.app = app
        self.title = app.title
        self.plugins = root + "/var/opt/hmi/data/rw/Plugins"
        self.home = self.plugins + "/" + app.folder
        self.ram = root + "/fs/ram3"
        r = self.ram + "/" + app.ram
        self.logs = [(t, r + n) for t, n in app.logs]
        self.page_log = r + "-page.log"
        self.reader_log = r + "-reader.log"
        self.reader_out = r + "-reader.out"    # NBT Dash's reader's stdout and stderr, from the page's start
        self.faults = r + "-faults"            # NBT Dash's reader's last fault scan, for the page
        self.loaded = r + "-loaded"
        self.pending = r + "-uninstall"
        self.probe_dir = r + "-probe"          # NBT Dash: a copy of the reader in RAM, when nothing is installed
        self.probe_log = r + "-probe.log"
        self.stop = r + "-stop"                # NBT HUD: its service ends at once when this appears
        self.hmi_lib = root + "/opt/hmi/lib"
        # on every original NBT; nbt-aacp's installer (preflight) tells one from an NBT Evo or another unit by it
        self.nbt_player = root + "/opt/mm/bin/NmeCmdLine"


# the page's startup guard (platform/idrive/startup_guard.hpp and platform/wrapper-page/session.hpp): "attempt" marks an
# unproven start, "proven" a start that ran 2 minutes, "active"/"displayed" the first drawing
GUARD_FILES = ("armed", "attempt", "disabled", "proven", "active", "displayed")
MANIFEST = "manifest.json"
VERSION = "version"   # the installer's version, for the app's OPTION > About page
q = shlex.quote


# ---------------------------------------------------------------- transports

class LocalTransport:
    """runs the commands on this computer with sh; used by the tests and for a dry run against a copied file tree"""

    def run(self, command, stdin=b"", timeout=60):
        p = subprocess.run(["sh", "-c", command], input=stdin, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           timeout=timeout)
        return p.returncode, p.stdout

    def close(self):
        pass


# ---------------------------------------------------------------- the remembered password

def password_file():
    """outside the repository on purpose: it can never be committed or packed into local.7z"""
    return Path(os.environ.get("NBTDASH_PASSWORD_FILE") or Path.home() / ".nbtdash" / "password")


def saved_password():
    try:
        return password_file().read_text(encoding="utf-8").rstrip("\r\n") or None
    except OSError:
        return None


def private_folder(path):
    path.mkdir(parents=True, exist_ok=True, mode=0o700)
    if path == Path.home() / ".nbtdash":   # one made by an earlier version; never a folder someone else chose
        try:
            os.chmod(str(path), 0o700)
        except OSError:
            pass


def remember_password(password):
    path = password_file()
    private_folder(path.parent)
    temp = path.with_name(path.name + ".new")
    try:
        temp.unlink()   # a leftover or a link: the file below is always a new one, with its own mode
    except FileNotFoundError:
        pass
    fd = os.open(str(temp), os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_NOFOLLOW", 0), 0o600)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write(password + "\n")
        os.replace(str(temp), str(path))
    except OSError:
        temp.unlink()   # never leave the password in a second file
        raise


def forget_password():
    try:
        password_file().unlink()
        return True
    except OSError:
        return False


# the NBT's SSH server is old: current OpenSSH (Windows 10/11, macOS) refuses its host key and MAC unless allowed
# again (nbt-aacp docs/WORKFLOW.md). Only options OpenSSH has known for years, so an older ssh does not reject them:
# PubkeyAcceptedKeyTypes is the old name of PubkeyAcceptedAlgorithms, which a newer ssh still takes.
LEGACY_SSH = ["-o", "HostKeyAlgorithms=+ssh-rsa", "-o", "MACs=+hmac-sha1", "-o", "PubkeyAcceptedKeyTypes=+ssh-rsa"]


def ssh_args(ip, port, user, command, batch):
    return ["ssh", "-o", "ConnectTimeout=10", "-o", "StrictHostKeyChecking=accept-new"] + LEGACY_SSH + \
        ["-p", str(port)] + (["-o", "BatchMode=yes"] if batch else []) + ["--", f"{user}@{ip}", command]


def no_console(batch):
    """the window app on Windows: without this each ssh flashes a console window"""
    return {"creationflags": subprocess.CREATE_NO_WINDOW} if batch and os.name == "nt" else {}


OUTPUT_ENDS_S = 5   # how long a command's output may still come after its exit status


def drain(channel, timeout):
    """exit code and stdout of a finished paramiko channel. stderr is read too, and dropped: stdout and stderr share
    the channel's window, so a command that writes a lot of errors would otherwise stall. SSH lets output come after
    the exit status, so only the end of the output counts as the end: never a part taken for the whole"""
    import time
    out = []
    deadline = time.monotonic() + timeout
    exited = False
    while True:
        if channel.recv_ready():
            out.append(channel.recv(65536))
        elif channel.recv_stderr_ready():
            channel.recv_stderr(65536)
        elif channel.exit_status_ready() and (channel.eof_received or channel.closed):
            break
        elif channel.exit_status_ready() and not exited:
            exited = True
            deadline = min(deadline, time.monotonic() + OUTPUT_ENDS_S)
        elif time.monotonic() > deadline:
            if exited:
                raise Lost("The connection to the head unit ended in the middle of an answer")
            raise Lost(f"No answer from the head unit within {timeout} s")
        else:
            time.sleep(0.01)
    while channel.recv_ready():   # what came with the exit status
        out.append(channel.recv(65536))
    code = channel.recv_exit_status()
    if code == -1:   # paramiko's answer when the channel closed without one, as when the cable is pulled
        raise Lost("The connection to the head unit ended in the middle of a command")
    return code, b"".join(out)


def known_hosts_file():
    """the head units' SSH keys as first seen, next to the remembered password"""
    return password_file().with_name("known_hosts")


class HostKeys:
    """paramiko's answer to a head unit it has not seen: keep its key. A changed key never comes here, paramiko refuses
    it before the password is sent"""

    @staticmethod
    def missing_host_key(client, hostname, key):
        client.get_host_keys().add(hostname, key.get_name(), key)
        save_host_keys(client)


def save_host_keys(client):
    path = known_hosts_file()
    try:
        private_folder(path.parent)
        client.save_host_keys(str(path))
    except OSError as e:
        print(f"  [!] the head unit's SSH key could not be kept in {path}: {e}")


class SshTransport:
    """paramiko when installed; otherwise the system's ssh command. batch=True (the window app) never prompts on a
    terminal: it needs paramiko with a password, or an SSH key"""

    def __init__(self, ip, port, user, password=None, batch=False):
        self.target = (ip, port, user)
        self.client = None
        self.password = password
        self.batch = batch
        self.used_password = None   # the password that signed in, so the caller can remember it
        try:
            import paramiko  # noqa: F401
        except ImportError:
            if saved_password() and not batch:
                print("  (a password is remembered, but only paramiko can use it: pip install \"paramiko>=3.4,<4\")")
            self._system_ssh_port()   # every command then asks for the password unless an SSH key is set up
            return
        self._paramiko()

    def _system_ssh_port(self):
        ip, port, user = self.target
        for p in ([port] if port else [22, 31]):
            args = ssh_args(ip, p, user, "true", self.batch)
            if subprocess.run(args, timeout=120, **no_console(self.batch)).returncode == 0:
                self.target = (ip, p, user)
                return
        raise Stop(f"Cannot connect to {ip} over SSH (ports {port or '22, 31'})")

    def _paramiko(self):
        import getpass
        import paramiko
        ip, port, user = self.target
        password = self.password or os.environ.get("NBTDASH_PASSWORD") or saved_password()
        last, refused, asked = None, False, False
        for p in ([port] if port else [22, 31]):
            client = paramiko.SSHClient()
            client.set_missing_host_key_policy(HostKeys())
            try:
                client.get_host_keys().load(str(known_hosts_file()))
            except OSError:
                pass   # the first head unit
            except Exception as e:  # noqa: BLE001 - a damaged file must not pass for "never seen"
                raise Stop(f"{known_hosts_file()} is damaged ({e}). Delete it and try again.")
            while True:
                try:
                    # the old server signs with SHA-1 RSA only; this is for our key, the host key check is unchanged
                    client.connect(ip, port=p, username=user, password=password, timeout=10, look_for_keys=True,
                                   allow_agent=True,
                                   disabled_algorithms={"pubkeys": ["rsa-sha2-512", "rsa-sha2-256"]})
                    self.client = client
                    self.used_password = password
                    client.get_transport().set_keepalive(15)   # a pulled cable is noticed
                    return
                except paramiko.BadHostKeyException:
                    # before the password was sent. Another car at the same address, or new software, is the usual reason
                    if not confirm(f"The head unit at {ip} has another SSH key than last time. That is normal for "
                                   "another car or after new head unit software; otherwise something else may be "
                                   "answering at this address, and it would get your password. Trust the new key?", False):
                        raise Stop(f"The SSH key of {ip} has changed. Nothing was sent to it.")
                    client.get_host_keys().pop(ip if p == 22 else f"[{ip}]:{p}")
                except paramiko.AuthenticationException:
                    if password is None and self.batch:
                        raise Stop(f"{user}@{ip} needs a password: type it in the Password field")
                    refused = refused or password is not None
                    if self.batch or asked:
                        break
                    if password is not None:
                        print(f"  {user}@{ip} did not accept the password.")
                    password, asked = getpass.getpass(f"Password for {user}@{ip}: "), True
                except Exception as e:  # noqa: BLE001 - any failure here means "try the next port"
                    last = e
                    break
        if refused:   # it answered, so the other port's failure says nothing
            raise Stop(f"Wrong password: {user}@{ip} did not accept it" +
                       (". Type it again in the Password field" if self.batch else ""))
        raise Stop(f"Cannot connect to {ip} over SSH (ports {port or '22, 31'}): {last}")

    def run(self, command, stdin=b"", timeout=60):
        if self.client:
            import paramiko
            try:
                chan_in, chan_out, _ = self.client.exec_command(command, timeout=timeout)
                if stdin:
                    chan_in.write(stdin)
                channel = chan_in.channel
                channel.shutdown_write()
                return drain(channel, timeout)
            except (paramiko.SSHException, EOFError, OSError) as e:
                raise Lost(f"The connection to the head unit failed: {e or type(e).__name__}")
        ip, port, user = self.target
        args = ssh_args(ip, port or 22, user, command, self.batch)
        try:
            p = subprocess.run(args, input=stdin, stdout=subprocess.PIPE, timeout=timeout, **no_console(self.batch))
        except subprocess.TimeoutExpired:
            raise Lost(f"No answer from the head unit within {timeout} s")
        if p.returncode == 255:
            raise Lost(f"SSH to {ip} failed (port {port or 22}); try --port 31")
        return p.returncode, p.stdout

    def close(self):
        if self.client:
            self.client.close()


# ---------------------------------------------------------------- the head unit

# ---------------------------------------------------------------- what may be sent (as nbt-aacp's refused())

READERS = {"test", "ls", "cat", "uname", "echo", "["}          # change nothing
WRITERS = {"rm", "mv", "chmod", "mkdir", "touch"}             # every path they name must be the app's own
KEYWORDS = {"if", "then", "elif", "else"}
OPTIONS = {"rm": {"-f", "-r", "-rf"}, "mkdir": {"-p"}, "chmod": set(), "mv": set(), "touch": set()}
ENVIRONMENT = {"LD_LIBRARY_PATH", "PATH"}


def own_path(layout, path):
    """the app's folder, a file in it, its probe folder in RAM or a file in it, or one of its own RAM files"""
    if not path.startswith("/") or "//" in path or path.endswith("/") or "\0" in path:
        return False
    parts = path.split("/")
    if any(part in (".", "..") for part in parts) or any(c in path for c in "*?[]{}~"):
        return False
    folder, name = posixpath.split(path)
    if path in (layout.home, layout.probe_dir) or folder in (layout.home, layout.probe_dir):
        return True
    return folder == layout.ram and name.startswith(layout.app.ram)


OPERATORS = "();<>|&"


class Quoted(str):
    """a word with a quoted part: to sh it is never a keyword or an assignment"""


def shell_tokens(command):
    """[(text, is_operator)] of one command line, as sh reads it. Not shlex: it forgets what was quoted, so '&&' passed
    for a separator, and it takes a # in the middle of a word for a comment. ValueError for what is never sent"""
    tokens, word, quoted, i, end = [], None, False, 0, len(command)

    def close():
        # the whole word: a quoted piece of a longer name, as shlex.quote writes a ', is just part of it
        if word is not None:
            if quoted and word and all(x in OPERATORS for x in word):
                raise ValueError("a quoted shell operator")
            tokens.append((Quoted(word) if quoted else word, False))

    while i < end:
        c = command[i]
        if c in " \t" or c in OPERATORS:
            close()
            word, quoted = None, False
            j = i + 1
            if c in OPERATORS:
                while j < end and command[j] in OPERATORS:
                    j += 1
                tokens.append((command[i:j], True))
            i = j
            continue
        if c == "#" and word is None:
            raise ValueError("a comment")
        word = word or ""
        if c in "'\"":
            j = command.find(c, i + 1)
            if j < 0:
                raise ValueError("a quote that is not closed")
            part = command[i + 1:j]
            if c == '"' and any(x in part for x in "`$\\"):
                raise ValueError("a variable, a command substitution or an escape")
            quoted = True
            word += part
            i = j + 1
            continue
        if c in "`$\\":
            raise ValueError("a variable, a command substitution or an escape")
        word += c
        i += 1
    close()
    return tokens


def refused(command, layout):
    """why a command may not go to the head unit, or None. Before anything is sent, as nbt-aacp's installer does
    (its refused(), docs/CAR-SAFETY.md): no change outside the app's own places, no "." or "..", wildcard, variable or
    command substitution in a command, no program the installer does not run itself (so no kill, slay or shutdown),
    and only the shell operators && ; and the > of an upload"""
    if any(c in command for c in "\n\r\0"):
        return "a line break"
    try:
        tokens = shell_tokens(command)
    except ValueError as e:
        return str(e)
    commands, current = [], []
    for token, operator in tokens:
        if operator and token in ("&&", ";"):
            commands.append(current)
            current = []
        elif operator and token != ">":
            return f"the shell operator {token}"
        else:
            current.append(token)
    commands.append(current)
    for words in commands:
        while words and words[0] in KEYWORDS and not isinstance(words[0], Quoted):
            words = words[1:]
        if not words or words == ["fi"]:
            continue
        while (words and not isinstance(words[0], Quoted) and "=" in words[0]
               and words[0].split("=", 1)[0] in ENVIRONMENT):
            words = words[1:]
        if not words:
            return "an assignment without a program"
        program, args = words[0], words[1:]
        if ">" in args:
            if program != "cat" or args[:-1] != [">"] or not own_path(layout, args[-1]):
                return "a > other than an upload into the app's own folder"
            continue
        if program in READERS:
            continue
        if program in WRITERS:
            if program == "chmod":
                if not args or not args[0].isdigit():
                    return "chmod without a numeric mode"
                args = args[1:]
            paths = [a for a in args if not a.startswith("-")]
            bad = [a for a in args if a.startswith("-") and a not in OPTIONS[program]]
            if bad:
                return f"the option {bad[0]} for {program}"
            if not paths:
                return f"{program} without a path"
            outside = [a for a in paths if not own_path(layout, a)]
            if outside:
                return f"{program} on {outside[0]}, which is not the app's own"
            continue
        if own_path(layout, program) and posixpath.dirname(program) in (layout.home, layout.probe_dir):
            continue   # the app's own program (probe), from its own folder
        return f"the program {program}, which the installer does not run"
    return None


class Car:
    def __init__(self, transport, layout):
        self.t = transport
        self.l = layout

    def run(self, command, stdin=b"", check=True, timeout=120):
        why = refused(command, self.l)
        if why:
            raise Stop(f"Refusing to send a command to the head unit ({why}): {command}")
        code, out = self.t.run(command, stdin=stdin, timeout=timeout)
        if check and code != 0:
            raise Stop(f"Command failed on the head unit (code {code}): {command}")
        return code, out

    def test(self, flag, path):
        return self.run(f"test {flag} {q(path)}", check=False)[0] == 0

    def ls(self, path):
        # one name per line, so names with spaces stay whole
        _, out = self.run(f"ls -a1 {q(path)}")
        return sorted(n for n in out.decode("latin1").splitlines() if n and n not in (".", ".."))

    def kind(self, path):
        """L (link), D (folder), F (file) or ? in one command"""
        p = q(path)
        _, out = self.run(f"if [ -L {p} ]; then echo L; elif [ -d {p} ]; then echo D; elif [ -f {p} ]; then echo F; "
                          f"else echo '?'; fi", check=False)
        kind = out.decode("latin1").strip()
        if not kind:   # it always answers
            raise Lost(f"No answer from the head unit about {path}")
        return kind

    def read(self, path):
        """a file read twice; both reads must match"""
        _, a = self.run(f"cat {q(path)}", timeout=300)
        _, b = self.run(f"cat {q(path)}", timeout=300)
        if a != b:
            raise Stop(f"{path} read differently twice; the connection is not reliable")
        return a

    # every change goes through here: only plain names inside the app's own folder (or its probe folder in RAM)
    def _mine(self, name, folder=None):
        folder = folder or self.l.home
        if folder not in (self.l.home, self.l.probe_dir):
            raise Stop(f"Refusing to write in {folder}")
        if not name or "/" in name or name in (".", "..") or name.startswith("-") or "\0" in name:
            raise Stop(f"Refusing a file name outside {folder}: {name!r}")
        path = posixpath.join(folder, name)
        if posixpath.dirname(path) != folder:
            raise Stop(f"Refusing a path outside {folder}: {path}")
        return path

    def write(self, name, data, mode="0644", folder=None):
        path = self._mine(name, folder)
        temp = self._mine(name + ".new", folder)
        if self.test("-L", path) or (self.test("-e", path) and not self.test("-f", path)):
            raise Stop(f"{path} is not a plain file. Stopping.")
        self.run(f"rm -f {q(temp)}")
        self.run(f"cat > {q(temp)}", stdin=data)
        back = self.read(temp)
        if hashlib.sha256(back).digest() != hashlib.sha256(data).digest():
            self.run(f"rm -f {q(temp)}", check=False)
            raise Stop(f"{name} did not read back identical ({len(back)} of {len(data)} bytes). Nothing was replaced.")
        self.run(f"chmod {mode} {q(temp)} && mv {q(temp)} {q(path)}")

    def remove(self, name):
        path = self._mine(name)
        if self.test("-d", path) and not self.test("-L", path):
            raise Stop(f"{path} is a folder. Removing nothing.")
        self.run(f"rm -f {q(path)}")

    def remove_home(self):
        if self.test("-L", self.l.home):
            raise Stop(f"{self.l.home} is a symbolic link. Removing nothing.")
        left = self.ls(self.l.home)
        if left:
            raise Stop(f"{self.l.home} is not empty: {', '.join(left)}")
        self.run(f"rm -r {q(self.l.home)}")   # the head unit has no rmdir; the folder was checked to be empty


ASK = None   # the window app sets this to a dialog; the terminal asks for YES


def confirm(question, assume):
    if assume:
        return True
    if ASK is not None:
        return bool(ASK(question))
    return input(f"\n{question}\nType YES to continue: ").strip().upper() == "YES"


# ---------------------------------------------------------------- payload

def plain_name(name):
    """a file name the installer writes or removes: nothing that leaves its folder, here or on the head unit"""
    return name not in ("", ".", "..") and not name.startswith("-") and not any(c in name for c in "/\\:\0\n\r*?[]{}~")


def load_payload(folder):
    """payload.json: {"files": {"name": {"mode": "0755"}, ...}} next to the files the build made"""
    folder = Path(folder)
    spec = folder / "payload.json"
    if not spec.is_file():
        raise Stop(f"No build to install: {spec} is missing. Build the page and the reader first (docs/BUILD.md).")
    files = json.loads(spec.read_text())["files"]
    out = {}
    for name, info in files.items():
        if (not plain_name(name) or name in GUARD_FILES or name in (MANIFEST, VERSION) or name.endswith(".new")):
            raise Stop(f"payload.json names a file the installer will not write: {name!r}")
        mode = info.get("mode", "0644")
        if not isinstance(mode, str) or not re.fullmatch(r"0?[0-7]{3}", mode):
            raise Stop(f"payload.json gives {name} a mode the installer will not set: {mode!r}")
        data = (folder / name).read_bytes()
        out[name] = (data, mode)
    if not out:
        raise Stop("payload.json lists no files")
    return out


# ---------------------------------------------------------------- commands

def check(car, payload=None, need_qnx=True):
    print(f"\n--- Check (changes nothing)")
    problems = []
    if need_qnx:
        _, out = car.run("uname -a", check=False)
        if b"QNX" not in out:
            problems.append("this is not a QNX head unit")
        if not car.test("-x", car.l.nbt_player):
            problems.append(f"{car.l.nbt_player} is missing: not an original NBT (NBT Evo and others are not supported)")
    if not car.test("-d", car.l.plugins):
        problems.append(f"{car.l.plugins} is missing: not an original NBT, or not reachable")
    elif not car.test("-w", car.l.plugins):
        problems.append(f"{car.l.plugins} cannot be written")
    if car.test("-L", car.l.home):
        problems.append(f"{car.l.home} is a symbolic link")
    if not car.test("-d", car.l.ram):
        problems.append(f"{car.l.ram} is missing (the startup guard and the logs need it)")
    if car.test("-e", car.l.pending):
        problems.append("an uninstall is unfinished: restart the head unit, then run 'uninstall'")
    if payload is not None:
        print(f"  [i] build to install: {len(payload)} files, {sum(len(d) for d, _ in payload.values())} bytes")
        problems += plugin_clashes(car, payload)
    print("  [i] the coding REMOTE_HMI (HU_NBT) cannot be checked from here; without it iDrive loads no plugin page. "
          "Leave TERMINAL_UI as it is: myNBT reports a black screen on several cars after coding it")
    print(f"  [i] to stop the app without SSH: a USB stick with a file {car.l.app.kill_file} (or disable_aacp.txt, or "
          "BimmerConnect Lite's disable_bimmerconnectlite.txt)")
    for p in problems:
        print(f"  [X] {p}")
    if not problems:
        print("  [ok] the head unit looks ready")
    return problems


def manifest_keys(text):
    """the plugin's name and its connector ids, from a manifest's text"""
    name = re.search(r"<name>\s*([^<]*?)\s*</name>", text)
    return (name.group(1) if name else None), set(re.findall(r"<id>\s*(\d+)\s*</id>", text))


def plugin_clashes(car, payload):
    """another plugin with this app's name or one of its connector ids: two plugins on one connector have not been
    tried on any car, so the installer does not find out in the car (read only)"""
    ours = [manifest_keys(data.decode("latin1")) for name, (data, _) in payload.items() if name.endswith(".manifest")]
    if not ours or not car.test("-d", car.l.plugins):
        return []
    problems = []
    for folder in car.ls(car.l.plugins):
        path = posixpath.join(car.l.plugins, folder)
        if folder == car.l.app.folder or car.kind(path) != "D":
            continue
        for name in car.ls(path):
            if not name.endswith(".manifest") or car.kind(posixpath.join(path, name)) != "F":
                continue
            theirs, ids = manifest_keys(car.read(posixpath.join(path, name)).decode("latin1"))
            for our_name, our_ids in ours:
                for same in sorted(our_ids & ids):
                    problems.append(f"the plugin in {folder} uses the connector id {same} too")
                if our_name and theirs == our_name:
                    problems.append(f"the plugin in {folder} has the same name, {our_name}")
    return problems


def walk(car, remote, local):
    count = 0
    try:
        local.mkdir(parents=True, exist_ok=True)
    except OSError as e:   # a name this computer's file system does not take
        print(f"  [!] not saved: {remote} ({e})")
        return 0
    for name in car.ls(remote):
        path = posixpath.join(remote, name)
        # a plain name on the head unit can leave the backup folder here: \ and C: on Windows
        if "/" in name or (os.name == "nt" and ("\\" in name or ":" in name)):
            print(f"  [!] not saved, its name is not a file name on this computer: {path}")
            continue
        kind = car.kind(path)
        if kind == "L":
            continue
        if kind == "D":
            count += walk(car, path, local / name)
        elif kind == "F":
            data = car.read(path)
            try:
                (local / name).write_bytes(data)
                count += 1
            except OSError as e:   # a name this computer's file system does not take
                print(f"  [!] not saved: {path} ({e})")
        else:
            print(f"  [!] not saved, neither a file nor a folder: {path}")
    return count


def backup(car, backups):
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    target = Path(backups) / stamp
    print(f"\n--- Backup to {target}")
    count = walk(car, car.l.plugins, target / "Plugins")
    sums = {p.relative_to(target).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(target.rglob("*")) if p.is_file()}
    (target / "SHA256SUMS.json").write_text(json.dumps(sums, indent=1))
    print(f"  [ok] {count} files saved, each read twice")
    return target


HMI_LIBS = ("libAppFramework.A.so", "libCoreFramework.A.so")


def get_libs(car, folder):
    """the two BMW libraries the head unit build links against, read twice each from /opt/hmi/lib; nothing on the
    head unit changes. They are BMW's: keep them on your PC and in your private build archive, never in a repo."""
    target = Path(folder)
    print(f"\n--- The two build libraries from {car.l.hmi_lib} to {target}")
    found = {}
    for name in HMI_LIBS:
        path = posixpath.join(car.l.hmi_lib, name)
        if car.test("-L", path) or not car.test("-f", path):
            raise Stop(f"{path} is not on this head unit as a plain file. Nothing was copied.")
        data = car.read(path)
        if data[:4] != b"\x7fELF":
            raise Stop(f"{path} is not a library (no ELF header). Nothing was copied.")
        found[name] = data
    target.mkdir(parents=True, exist_ok=True)
    for name, data in found.items():
        (target / (name + ".new")).write_bytes(data)
        os.replace(target / (name + ".new"), target / name)
        print(f"  [ok] {name}: {len(data)} bytes, SHA-256 {hashlib.sha256(data).hexdigest()}")
    return target


def probe(car, payload_dir, saved_to, assume):
    """The first read in a car, before anything is installed: the reader runs once with --probe, asks the engine and
    gearbox who they are, reads each value once, makes one fault scan (read only, nothing cleared), logs every frame and
    leaves within a minute. With the app installed it runs the installed copy; otherwise a copy in RAM (/fs/ram3),
    removed afterwards, so the flash is not touched. The log comes back to this PC."""
    print("\n--- Probe: one read of the engine and gearbox units")
    installed = car.test("-x", posixpath.join(car.l.home, "nbt_dash_reader"))
    payload = None
    if not installed:
        payload = {n: v for n, v in load_payload(payload_dir).items() if n == "nbt_dash_reader" or n.endswith(".cfg")}
        if "nbt_dash_reader" not in payload:
            raise Stop("The build has no nbt_dash_reader.")
    where = "the installed reader" if installed else "a copy of the reader in RAM (removed afterwards)"
    if not confirm("Run a one-time read with " + where + ": it asks the engine and gearbox units who they are, reads "
                   "each dashboard value once and their fault codes once. Read only, nothing is cleared or written to "
                   "the car's units. Ignition on, about a minute.", assume):
        raise Stop("Cancelled. Nothing was run.")
    folder = car.l.home if installed else car.l.probe_dir
    if not installed and car.test("-L", folder):   # before the try: what stopped us is not removed afterwards
        raise Stop(f"{folder} is a symbolic link. Stopping.")
    try:
        if not installed:
            car.run(f"rm -rf {q(folder)} && mkdir -p {q(folder)}")
            for name, (data, mode) in sorted(payload.items()):
                car.write(name, data, mode, folder=folder)
        # the environment the page gives the reader (platform/wrapper-page/launch.hpp): over SSH the MOST library's
        # own libraries are not found without it (myNBT 3a36d8ce)
        env = "LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib:/boot/lib PATH=/bin:/usr/bin:/boot/bin"
        code, _ = car.run(f"{env} {q(posixpath.join(folder, 'nbt_dash_reader'))} --probe {q(folder)}", check=False,
                          timeout=120)
    finally:
        if not installed:
            car.run(f"rm -rf {q(car.l.probe_dir)}", check=False)
    meaning = {0: "finished", 4: "another tunnel reader was running (close its page and try again)",
               5: "no tunnel (iDrive not running, or no answer from it)", 6: "the session ended early (see the log)",
               7: "a kill file is on a USB stick", 8: "a value file did not load"}
    print(f"  reader exit {code}: {meaning.get(code, 'unexpected')}")
    log = car.read(car.l.probe_log) if car.test("-f", car.l.probe_log) else b""
    target = Path(saved_to) / ("probe-" + datetime.datetime.now().strftime("%Y%m%d-%H%M%S") + ".log")
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(log)
    for line in log.decode("latin1").splitlines()[-40:]:
        print("  " + line)
    print(f"  [ok] the whole log is in {target}")
    return code


def installed_files(car):
    """name -> SHA-256 from the installed manifest; {} without one, None when it cannot be read"""
    path = posixpath.join(car.l.home, MANIFEST)
    if not car.test("-f", path):
        return {}
    try:
        files = json.loads(car.read(path))["files"]
        return {n: d for n, d in files.items() if plain_name(n)}
    except (ValueError, KeyError, TypeError, AttributeError):
        return None


def install(car, payload, assume, need_qnx=True):
    problems = check(car, payload, need_qnx)
    if problems:
        raise Stop("Not installing:\n  - " + "\n  - ".join(problems))
    if not confirm(f"Copy {car.l.title} ({len(payload)} files) to {car.l.home} and switch it on.", assume):
        raise Stop("Cancelled. Nothing was changed on the head unit.")
    print("\n--- Install")
    if not car.test("-d", car.l.home):
        car.run(f"mkdir -p {q(car.l.home)}")
    car.remove("armed")          # switched off first: nothing runs while files change
    sums = {name: hashlib.sha256(data).hexdigest() for name, (data, _) in payload.items()}
    # files of the last install that this one no longer has; only plain names the installer itself could have written
    own = car.l.app.own_files + car.l.app.proofs + GUARD_FILES + (MANIFEST, VERSION)
    stale = {n: d for n, d in (installed_files(car) or {}).items()
             if n not in sums and n not in own}
    try:
        # first what will be here: an uninstall after an interrupted copy then knows the app's files
        car.write(MANIFEST, json.dumps({"files": dict(stale, **sums), "complete": False}, indent=1).encode())
        for name, (data, mode) in sorted(payload.items()):
            car.write(name, data, mode)
            print(f"  [ok] {name}  ({len(data)} bytes, read back identical)")
        for name in sorted(stale):
            car.remove(name)
            print(f"  [ok] {name} removed: no longer part of the app")
    except Stop as e:
        raise Stop(f"{e}\nThe app stays switched off (not armed), so it will not start.")
    # NBT HUD before 0.8.0 asked no cluster what it is and proved its drawing on the 6WA-full's fields. The proof goes, as for every
    # new build; that this car was drawn on so stays, for a start at which the cluster does not answer
    if "draw-proven" in car.l.app.proofs and car.test("-e", posixpath.join(car.l.home, "draw-proven")) \
            and not car.test("-e", posixpath.join(car.l.home, "cluster")):
        car.write("drawn-before", b"1\n")
    for name in GUARD_FILES + car.l.app.proofs:
        car.remove(name)
        car.remove(name + ".tmp")
    car.write(MANIFEST, json.dumps({"files": sums}, indent=1).encode())
    car.write(VERSION, (version() + "\n").encode("ascii", "replace"))
    car.write("armed", b"1\n")
    print(f"""  [ok] switched on

Now:
  1. Restart iDrive: "Reboot head unit" here ("reboot" in the terminal), or hold the volume button for about 30 seconds
     until the screen goes dark. Never run shutdown.
  2. Leave the head unit on for at least 3 minutes after the first start (an iDrive popup asks for it): a first start
     that does not run 2 minutes switches the app off, and "enable" switches it on again.
  3. Open {car.l.app.menu}.
  4. Check the reverse camera and PDC before you drive off.""")
    for line in car.l.app.extra:
        print("  " + line)


def verify(car):
    """the installed files against the manifest; returns a list of problems"""
    if not car.test("-f", posixpath.join(car.l.home, MANIFEST)):
        return ["no manifest: not installed by this installer, or installation unfinished"]
    try:
        manifest = json.loads(car.read(posixpath.join(car.l.home, MANIFEST)))
        files = dict(manifest["files"].items())
        if not all(plain_name(n) for n in files):
            raise ValueError("a name the installer does not write")
    except (ValueError, KeyError, TypeError, AttributeError):
        return ["the manifest is damaged: install again"]
    problems = [] if manifest.get("complete", True) else ["the installation was not finished: install again"]
    for name, digest in files.items():
        path = posixpath.join(car.l.home, name)
        if not car.test("-f", path):
            problems.append(f"{name} is missing")
        elif hashlib.sha256(car.read(path)).hexdigest() != digest:
            problems.append(f"{name} differs from what was installed")
    return problems


def status(car):
    print("\n--- Status")
    if not car.test("-d", car.l.home):
        print(f"  {car.l.title} is not installed.")
        return "absent"
    present = set(car.ls(car.l.home))
    problems = verify(car)
    if car.test("-e", car.l.pending):
        state = "uninstalling"
        print("  Uninstall started: restart the head unit, then run 'uninstall' again.")
    elif "disabled" in present:
        state = "disabled"
        why = car.read(posixpath.join(car.l.home, "disabled")).decode("latin1").strip()
        print(f"  SWITCHED OFF ({why or 'by hand'}). 'enable' switches it on again.")
    elif problems or "armed" not in present:
        state = "incomplete"
        print("  Incomplete installation: " + "; ".join(problems or ["not armed"]))
    else:
        state = "active"
        proven = "proven" in present
        print("  Installed and switched on" + (", proven (ran 2 minutes)" if proven else ", not proven yet"))
    if "draw-proven" in present:
        print("  HUD drawing proven (it drew 2 minutes once with this install)")
    elif "draw-attempt" in present:
        print("  HUD drawing not proven yet: the next start switches the HUD rpm off unless it draws 2 minutes now")
    for p in problems:
        print(f"  [X] {p}")
    if VERSION in present:
        print("  Version: " + car.read(posixpath.join(car.l.home, VERSION)).decode("latin1").strip())
    print("  Files: " + ", ".join(sorted(present)))
    return state


def set_enabled(car, on, assume):
    if not car.test("-d", car.l.home):
        raise Stop(f"{car.l.title} is not installed.")
    if on:
        if car.test("-e", car.l.pending):
            raise Stop("An uninstall is unfinished: restart the head unit, then run 'uninstall'.")
        problems = verify(car)
        if problems:
            raise Stop("Not switching on a damaged install: " + "; ".join(problems))
        if not confirm(f"Switch {car.l.title} on again (takes effect after an iDrive restart).", assume):
            raise Stop("Cancelled.")
        # every marker the startup guard reads, as install clears them: an "active" left from an interrupted first
        # display would switch the app off again at the next start
        for name in ("disabled", "attempt", "active"):
            car.remove(name)
            car.remove(name + ".tmp")
        car.write("armed", b"1\n")
    else:
        if not confirm(f"Switch {car.l.title} off (takes effect after an iDrive restart).", assume):
            raise Stop("Cancelled.")
        car.write("disabled", b"switched off with the installer\n")
    print("  [ok] done; restart iDrive (hold the volume button about 30 s)")


def uninstall(car, assume):
    print("\n--- Uninstall")
    if not car.test("-d", car.l.home):
        print(f"  {car.l.title} is not installed. Nothing to do.")
        return "absent"
    if car.test("-L", car.l.home):
        raise Stop(f"{car.l.home} is a symbolic link. Removing nothing.")
    present = car.ls(car.l.home)
    loaded = car.test("-e", car.l.loaded)
    if car.test("-e", car.l.pending) and loaded:
        print("  The app is switched off, but the head unit has not been restarted since. Restart it, then run "
              "'uninstall' again.")
        return "pending"
    if loaded:   # also after an interrupted install: iDrive keeps the library open
        if not confirm(f"Switch {car.l.title} off. Its files are removed after an iDrive restart.", assume):
            raise Stop("Cancelled. Nothing was changed.")
        car.run(f"touch {q(car.l.pending)}")
        car.remove("armed")
        print("  [ok] switched off (step 1 of 2). Restart iDrive (hold the volume button about 30 s), then run "
              "'uninstall' again.")
        return "pending"
    managed = set(GUARD_FILES) | {MANIFEST, VERSION} | {n + ".tmp" for n in GUARD_FILES} | {n for n in present if n.endswith(".new")}
    written = car.l.app.own_files + car.l.app.proofs   # a .tmp of these is left when the power goes during a write
    managed |= set(written) | {n + ".tmp" for n in written}
    listed = installed_files(car)
    if listed is None:
        print("  [!] The manifest is damaged: only the files known without it are removed. 'install' writes a new one.")
    managed |= set(listed or ())
    unknown = sorted(set(present) - managed)
    if not confirm(f"Remove the files of {car.l.title} from {car.l.home}.", assume):
        raise Stop("Cancelled. Nothing was changed.")
    car.remove("armed")
    for name in sorted(set(present) & managed):
        car.remove(name)
    car.run(f"rm -f {q(car.l.pending)}")
    if unknown:
        print(f"  [!] The folder is kept: it holds files that are not this app's: {', '.join(unknown)}")
        return "kept"
    car.remove_home()
    print(f"  [ok] {car.l.title} is uninstalled.")
    return "removed"


def logs(car):
    for title, path in car.l.logs:
        print(f"\n--- {title} ({path})")
        for suffix in (".old", ""):
            if car.test("-f", path + suffix):
                for line in car.read(path + suffix).decode("latin1").splitlines()[-60:]:
                    print("  " + line)


def save_logs(car, saved_to):
    """every log of the picked app, whole (with its .old), its status line and the names in its folder, copied to
    this PC. Only reads on the head unit. The logs are in RAM: a restart of the head unit empties them"""
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    target = Path(saved_to) / f"{car.l.app.key}-{stamp}"
    target.mkdir(parents=True, exist_ok=True)
    print(f"\n--- Logs of {car.l.title} to {target}")
    count = 0
    for title, path in car.l.logs:
        for suffix in (".old", ""):
            if car.kind(path + suffix) == "F":
                data = car.read(path + suffix)
                (target / posixpath.basename(path + suffix)).write_bytes(data)
                count += 1
                print(f"  [ok] {title}{' (older part)' if suffix else ''}: {len(data)} bytes")
    lines = [f"{car.l.title}, saved {stamp}", f"folder {car.l.home}:"]
    if car.kind(car.l.home) == "D":
        lines += ["  " + n for n in car.ls(car.l.home)]
    else:
        lines.append("  not installed")
    for name in ("loaded", "pending"):
        lines.append(f"{getattr(car.l, name)}: {'there' if car.test('-e', getattr(car.l, name)) else 'absent'}")
    (target / "state.txt").write_text("\n".join(lines) + "\n")
    if not count:
        print("  No logs in RAM: the app has not started since the head unit's last restart, or is not installed.")
    print(f"  [ok] {count} files and state.txt in {target}")
    return target


def faults(car=None, saved_to=None, record_file=None):
    """the last fault scan with descriptions. Only reads: a file in RAM over SSH, or a saved copy"""
    import faulttexts
    if record_file:
        record = Path(record_file).read_text(encoding="latin1")
    else:
        if not car.test("-f", car.l.faults):
            print("  No fault scan yet. Open the page's fault screen in iDrive (press the controller on the dashboard),"
                  " wait for the codes, then try again.")
            return None
        record = car.read(car.l.faults).decode("latin1")
        if saved_to:
            Path(saved_to).mkdir(parents=True, exist_ok=True)
            stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
            (Path(saved_to) / f"faults-{stamp}.txt").write_text(record, encoding="latin1")
    print()
    for line in faulttexts.describe(record):
        print("  " + line)
    return record


def hud_switch(car, on, assume):
    """NBT HUD's draw file, which its page's checkbox also writes: the service reads it twice a second"""
    if not car.test("-d", car.l.home):
        raise Stop(f"{car.l.title} is not installed.")
    if on and not confirm("Switch the engine speed in the head-up display on: NBT HUD then writes into the HUD's "
                          "navigation fields while no route is guided, and steps aside for CarPlay and the iDrive "
                          "navigation.", assume):
        raise Stop("Cancelled.")
    if on:
        car.write("draw", b"1\n")
    else:
        car.remove("draw")
    print(f"  [ok] HUD rpm switched {'on' if on else 'off'} (within a second, no restart needed)")
    return "hud-on" if on else "hud-off"


RESET = "nbt_reset"
# CarPlay's loader (valinet's nbt-aacp, and BimmerConnect Lite): the running slot has not run 2 minutes yet
SLOT_MARKS = ("nbt-aa-slot/unproven", "bcl-slot/unproven")


def unproven(car):
    """what a reboot right now would switch off: apps whose guard has not seen them run 2 minutes yet"""
    found = []
    for app in APPS.values():
        home = posixpath.join(car.l.plugins, app.folder)
        for title, attempt, proven in ((app.title, "attempt", "proven"), (app.title + "'s HUD rpm", "draw-attempt", "draw-proven"),
                                       (app.title + "'s Large gear", "gear-attempt", "gear-proven"),
                                       (app.title + "'s Dial", "dial-attempt", "dial-proven"),
                                       (app.title + "'s Sport", "sport-attempt", "sport-proven")):
            if attempt != "attempt" and attempt not in app.proofs:   # this app has no such proof: nothing to ask
                continue
            if car.test("-e", posixpath.join(home, attempt)) and not car.test("-e", posixpath.join(home, proven)):
                found.append(title)
    if any(car.test("-e", posixpath.join(car.l.ram, mark)) for mark in SLOT_MARKS):
        found.append("CarPlay's running version")
    return found


def can_sign_in(password=None):
    """as valinet's installer: SSH needs paramiko and a password; without them the reset goes through the gateway"""
    try:
        import paramiko  # noqa: F401
    except ImportError:
        return False
    return bool(password or os.environ.get("NBTDASH_PASSWORD") or saved_password())


def reboot(car, ip, assume):
    """Reboots the head unit as valinet's nbt-aacp installer does (main branch, reboot() and ssh_reset()): nbt_reset on
    the head unit over SSH, UDS 11 01 to its own diagnostic server at 127.0.0.1:6801. With car None (no SSH sign-in), or
    when nbt_reset is not installed, the same request from this PC through the car's gateway. No other fallback: a
    refused reset stays refused. Never shutdown, and no process is stopped."""
    print("\n--- Reboot head unit")
    question = "Really reboot the head unit? Do it parked: the screen, sound and reverse camera are gone until it is back."
    early = unproven(car) if car else []
    if early:
        question += (" NOT YET PROVEN: " + ", ".join(early) + ". A reboot before 2 minutes have run counts as a failed "
                     "start and switches it off. Better wait 2 minutes and try again.")
    if not confirm(question, assume):
        raise Stop("Cancelled. Nothing was sent.")
    if car:
        program = posixpath.join(car.l.home, RESET)
        if car.test("-x", program):
            print("  Rebooting the head unit (nbt_reset) ...")
            try:
                code, out = car.run(f"LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib {q(program)}", check=False, timeout=30)
            except Lost:
                code, out = -1, b""
            text = out.decode("latin1").strip()
            for line in text.splitlines():
                print("  " + line)
            if code > 0:
                raise Stop(f"nbt_reset failed ({code}): {text or 'no output'}")
            # -1: the connection ended before the exit code, as it can when the head unit goes down
            print("  [ok] The head unit is rebooting." if code == 0 else
                  "  The connection ended before the answer: the head unit should be rebooting. Look at its screen.")
            return "rebooting"
        print("  nbt_reset is not installed on the head unit yet, trying a direct reset over ENET ...")
    import gateway_reset
    try:
        gateway_reset.reset_from_laptop(ip, print)
    except gateway_reset.ResetError as e:
        raise Stop(str(e))
    print("  [ok] The head unit is rebooting.")
    return "rebooting"


ACTIONS = ("check", "backup", "libs", "probe", "install", "status", "disable", "enable", "uninstall", "logs",
           "save-logs", "faults", "hud-on", "hud-off", "reboot")
DASH_ONLY = ("libs", "probe", "faults")
HUD_ONLY = ("hud-on", "hud-off")


def perform(action, car, payload_dir=None, backups=None, assume=False, need_qnx=True, libs_dir=None, ip=DEFAULT_IP):
    """one action on a connected head unit; the terminal and the window app both come through here"""
    app = car.l.app
    if action in DASH_ONLY and app is not NBT_DASH:
        raise Stop(f"'{action}' is for NBT Dash only.")
    if action in HUD_ONLY and app is not NBT_HUD:
        raise Stop(f"'{action}' is for NBT HUD only.")
    if action in HUD_ONLY:
        return hud_switch(car, action == "hud-on", assume)
    if action == "libs":
        return get_libs(car, libs_dir or data_folder() / "local" / "hmi-libs")
    if action == "probe":
        return probe(car, payload_dir, Path(backups or data_folder() / "backups").parent / "probes", assume)
    if action == "reboot":
        return reboot(car, ip, assume)
    if action == "check":
        return check(car, need_qnx=need_qnx)
    if action == "backup":
        return backup(car, backups)
    if action == "install":
        return install(car, load_payload(payload_dir), assume, need_qnx)
    if action == "status":
        return status(car)
    if action in ("disable", "enable"):
        return set_enabled(car, action == "enable", assume)
    if action == "uninstall":
        return uninstall(car, assume)
    if action == "logs":
        return logs(car)
    if action == "save-logs":
        return save_logs(car, Path(backups or data_folder() / "backups").parent / "logs")
    if action == "faults":
        return faults(car, Path(backups or data_folder() / "backups").parent / "faults")
    raise Stop(f"unknown action {action}")


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("action", choices=ACTIONS + ("forget-password",))
    p.add_argument("--app", choices=sorted(APPS), default=NBT_DASH.key, help="which app (default nbt-dash)")
    p.add_argument("--ip", default=DEFAULT_IP)
    p.add_argument("--port", type=int, help="by default 22 is tried, then 31")
    p.add_argument("--user", default="root")
    p.add_argument("--payload", help="the build to install (default: the release's own, or build/<app>/payload)")
    p.add_argument("--backups", default=str(data_folder() / "backups"))
    p.add_argument("--libs", default=str(data_folder() / "local" / "hmi-libs"), help="where libs puts the two libraries")
    p.add_argument("--remember", action="store_true",
                   help="remember the password that signed in, on this computer only (" + str(password_file()) + ")")
    p.add_argument("--yes", action="store_true", help="do not ask before changes")
    p.add_argument("--file", help="faults: describe a saved fault record instead of reading the car")
    a = p.parse_args(argv)
    app = APPS[a.app]
    a.payload = a.payload or str(app.payload)
    car = None
    if a.action == "forget-password":
        print("Forgot the remembered password." if forget_password() else "No password was remembered.")
        return 0
    if a.action == "faults" and a.file:
        faults(record_file=a.file)
        return 0
    try:
        if a.action == "install":
            load_payload(a.payload)   # no build: stop before connecting
        password = None
        if a.action == "reboot" and not can_sign_in():
            import getpass
            try:
                import paramiko  # noqa: F401
                password = getpass.getpass(f"Password for {a.user}@{a.ip} (empty: reset through the car's gateway): ")
            except ImportError:
                pass
            if not password:
                reboot(None, a.ip, a.yes)
                return 0
        car = Car(SshTransport(a.ip, a.port, a.user, password=password), Layout(app=app))
        if a.remember and car.t.used_password:
            remember_password(car.t.used_password)
            print(f"  [ok] password remembered in {password_file()}")
        result = perform(a.action, car, a.payload, a.backups, a.yes, libs_dir=a.libs, ip=a.ip)
        return 1 if a.action == "check" and result else 0
    except Stop as e:
        print(f"\nSTOPPED: {e}")
        return 1
    finally:
        if car:
            car.t.close()


if __name__ == "__main__":
    sys.exit(main())
