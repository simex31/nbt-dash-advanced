# Design

How NBT Dash reads the car and the rules both apps follow. NBT HUD's own design is in
[its README](../apps/nbt-hud/README.md).

## Parts

| Part | Runs as | Does |
|---|---|---|
| Page (`apps/nbt-dash/page/`) | a plugin inside iDrive's process | draws the screens, starts the reader, asks for values only while visible |
| Reader (`apps/nbt-dash/reader/`) | a process of its own | sends the requests and writes the answers to small files in `/fs/ram3` |
| Core (`core/`) | part of the reader, and of the PC tests | all logic without head unit dependencies |

## Where the values come from

**iDrive's car data (CDS)**, the same on every car: coolant, engine oil, battery, outside and cabin temperature, range.

**The diagnostic tunnel**, MOST FBlock 06, instance F0, function 050:

```text
request  63 F0 31 01 0F 0B <unit> <len hi> <len lo> <UDS request>
answer   F0 63 71 01 0F 0B <unit> <len hi> <len lo> <UDS answer>
refusal  F0 63 7F 31 <nrc>          (the head unit itself says no)
```

## Knowing the car

When the page opens, the reader sends `22 F150` to the engine unit (0x12) and the gearbox unit (0x18). Each answers a
three-byte index that identifies its description file (SGBD). `profiles/index.cfg` maps the index to a value file; an
unknown index gets the generic file. A `car.cfg` with `engine <file>` or `gearbox <file>` forces one.
See [SUPPORT.md](SUPPORT.md).

## Fault codes

- One `19 02 0C` (pending and confirmed) per unit: engine, gearbox, and the second engine unit on twin-unit V8s. Only
  when the fault screen asks for it.
- Codes are shown as BMW's six hex digits with their state. The reader looks up each description in `dtc-texts.txt`
  when a scan finishes, so the page never opens that file.
- A reply that is cut, or does not cover the asked statuses, is shown as "incomplete", never as "no fault codes".
- Codes are never cleared.

## Screens

- One page with three screens: Engine, Fault codes and DPF. A page can only draw images, at most 60; the three screens
  share 57. Numbers are pictures of character pairs. The fault list is iDrive's own text list.
- Engine shows the first ten values ticked in OPTION. A value the car lacks makes room for the next.
- A value whose identifier is only a guess for that engine carries a question mark.
- A reader value older than 10 s, or three of its periods, is shown as `--`.

## Reader rules

**Requests**

- Read only, enforced by `allowed()` in `core/tunnel.hpp`.
- One request at a time, 250 ms apart; 2 s timeout, 5 s while a unit says it is busy, 5 s for a send to return.
- Nothing is asked unless iDrive's engine speed showed the engine running in the last 2 minutes.
- Nothing is sent while the page is hidden or iDrive is down. The reader leaves 10 s after the page stops asking.
- One tunnel reader at a time across apps, through a shared lock file. NBT HUD's reader for D, S or M takes it for one request at a
  time. It leaves the tunnel altogether when this page asks for values, and the reader waits for that before it connects, 1 s at most
  (`apps/nbt-hud/lever.hpp`, `NBT_DASH_LEVER_LINK_LOCK` in `core/lock.hpp`).

**Answers**

- An answer must match the unit, service and identifier asked. A broken frame or an answer from the wrong unit ends the
  session.
- A dynamic (`F303`) read takes only a reply of exactly the defined length.
- A repeated copy of an answer is dropped when it cannot answer the request in flight.

**Units that do not answer**

- After a miss the unit rests for 3 s, so a late answer meets no newer request.
- A unit that never answered is given up on after two misses. One that has answered is only asked less often: after
  3 s, 10 s, then every 60 s.
- When no unit answers, the reader rests 15 s and starts over, for as long as the page is open.
- "Busy" (NRC 21) and "no response" (NRC 25) from the head unit count as a miss.

## Resources

The page runs inside iDrive's process for as long as the car is on, so nothing may grow. These rules are checked on a
PC; they were not measured in a car.

| Risk | Rule |
|---|---|
| Memory in iDrive's process | the page uses no heap and no STL, only fixed-size members |
| Memory in the reader | buffers are made once; answers go through a fixed ring that drops and counts |
| File descriptors | every file is opened, used and closed in one go; only the shared lock stays open |
| RAM disk (`/fs/ram3`) | logs are capped at 64 KB plus one old file; no line per frame; records are replaced whole |
| Threads | one sender thread, made once |
| A send that never returns | nothing else is sent; after 5 s the run ends |
| A reader that keeps crashing | restarted three times quickly, then every 30 s; after six short runs not until the next visit |
| Page too large for iDrive | the build stops above the limits for images, description size and archive size |

## Startup guard

An app loads only when the installer armed it. The guard (`platform/idrive/startup_guard.hpp`) switches it off at the
next load when a start did not run for 2 minutes, or when iDrive restarts within the same boot. Once a start ran for
2 minutes, the install is proven and only watched within one boot. Kill files on a USB stick stop it without SSH:
`disable_nbtdash.txt` or `disable_nbthud.txt` for one app, `disable_aacp.txt` or `disable_bimmerconnectlite.txt` for
both.

## Installer

`installer/nbtdash.py` (terminal) and `installer/nbtdash_app.py` (window) share one core. It

- writes only inside the app's own folder; a backup of the whole Plugins folder is a button (and `backup`) of its own
- reads every upload back and compares its SHA-256 before moving it in, and arms the app last
- refuses commands with `..`, wildcards, variables or command substitution, and never runs kill, slay or shutdown
- refuses to install next to another plugin with the same name or connector id (NBT Dash 237, NBT HUD 238)
- uninstalls in two steps around a restart, because iDrive keeps a loaded library open
- reboots with a UDS `11 01` to the head unit's own diagnostic server (127.0.0.1:6801) over SSH, or through the car's
  gateway without a password; not tried in a car yet
