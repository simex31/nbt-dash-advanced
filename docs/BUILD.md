# Building

The PC parts (tests, simulator, previews and installer) need nothing private: `sh tools/run_tests.sh`.

## What the head unit build needs

Three things are not in this repository, and must not be added to it:

| In `local\` | What | Owner |
|---|---|---|
| `QNX650\` | QNX SDP 6.5.0 toolchain for Windows (or installed in `C:\QNX650`) | QNX/BlackBerry, licensed |
| `qnxconfig\` | its licence folder (or `C:\Program Files (x86)\QNX Software Systems`) | QNX/BlackBerry, licensed |
| `hmi-libs\libAppFramework.A.so`, `hmi-libs\libCoreFramework.A.so` | the two iDrive libraries every NBT plugin links against | BMW, from your own head unit |

`local/` is in `.gitignore`. You need your own licence for QNX SDP 6.5.0. The free licences for QNX 8 do not help, as SDP
8.0 cannot build for the head unit's QNX 6.5.

**The two libraries** come from your head unit over SSH, with **Get build libraries** in the installer window or

```
python installer/nbtdash.py libs
```

It only reads, and puts them in `local/hmi-libs/`. The stock NBT does not allow SSH; **Check** in the installer shows
whether yours does. Unlocking it changes the head unit's configuration and is at your own risk. The NBT projects in the
[credits](../README.md#credits) describe how.

**Check the setup:** `python tools/check_toolchain.py` finds the toolchain, the licence and the libraries, then compiles
the core.

## Build

Needs Python 3 with Pillow (`pip install pillow`).

```
python apps/nbt-dash/build.py     # makes build/nbt-dash/payload
python apps/nbt-hud/build.py      # makes build/nbt-hud/payload
```

`python installer/nbtdash.py install` installs the payload; add `--app nbt-hud` for NBT HUD.

## Package the installer

On a Windows PC with both payloads built:

```
python -m pip install -r installer/requirements.txt "pyinstaller>=6,<7"
python installer/build_release.py --version 0.1.0
```

This makes `build/release/` with the Windows `.exe`, the Python zip for macOS, Linux and the terminal, the licences and
`SHA256SUMS.txt`, and starts the `.exe` once to check it.

## GitHub Actions

`.github/workflows/build.yml` runs the PC tests on every push. A push that only changes `docs/` or Markdown files (other
than NOTICE.md) runs nothing. On `main`, on a version tag and on a manual run it also builds both apps and the installer,
once the toolchain is set up. Until then those jobs are skipped.

**Setup:**

1. Put the toolchain, its licence and the two libraries in `local\` as in the table above.
2. Pack the folder with a password (`-mhe=on` also hides the file names):
   ```
   "C:\Program Files\7-Zip\7z.exe" a -mhe=on -p local.7z local
   ```
3. In a **private** repository, make a release tagged `toolchain` and attach `local.7z`. Set `TOOLCHAIN_REPO` in
   `build.yml` to that repository.
4. Create a fine-grained token limited to that repository, with Contents: Read-only.
5. Add two secrets to this repository: `TOOLCHAIN_TOKEN` with the token and `RES_7Z_PASSWORD` with the password.

Without a token, the workflow downloads `local.7z` from the URL in the secret `VM_ARCHIVE_URL`. That must be a direct
download that works without a browser.

> **Never attach `local.7z` to a release of a public repository.** The archive holds licensed files, and everyone can
> download a public repository's releases. Without a token or a URL, the workflow looks for the archive in this
> repository's own `toolchain` release; that is only for a private repository.

There is no `pull_request` trigger, so code from other people's pull requests never sees the secrets.

**Releases:** each push to `main` that builds is tagged with the next version (the last number goes up by one) and
published as a pre-release. For a bigger step, push a tag of your own, and the next push goes on from there:

```
git tag v0.2.0
git push origin v0.2.0
```
