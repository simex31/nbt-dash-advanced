# Known failure modes, and the guard against each

What is known to go wrong with apps on the original NBT head unit, gathered from public projects for the NBT and NBT
Evo (credited in [NOTICE.md](../NOTICE.md)) and from this project's own test car, and what NBT Dash and NBT HUD do about
it.

**Tags:** CAR = seen on a real car; EMULATOR = seen in the emulator; CODE = known only from code or documentation;
CLAIM = reported without a log. "Tested" means a PC test covers the guard.

## The MOST client and the diagnostic tunnel

| Finding | Tag | What the apps do |
|---|---|---|
| The original NBT's server is `MOSTSubSystemIntel.DSYSMOSTServer` interface 4.4 (NBT Evo: 4.5) | CAR | 4.3 is asked for: a server takes clients of its own major version up to its own minor (nbt-aacp; not yet seen on this project's car) |
| On one 2013 F31, 4.4 never attaches; 4.0 to 4.3 do | CAR | 4.3 is asked for; if NBT Dash's registration is never answered, its next start tries the next lower version, tested |
| The tunnel's MOST address changes with every iDrive start | CAR | the registry is read on every attach (`core/route.hpp`), tested |
| Address 0, FFFF or two addresses for the tunnel | CODE | the tunnel is not used, tested |
| Replies for other tunnel clients arrive too | CODE | only results addressed to this client count, tested |
| The tunnel has no transaction id | CODE | unit, service and identifier are checked; a mismatch ends the session |
| The same message can arrive twice | CLAIM | an exact repeat is dropped when it cannot answer the request in flight, tested |
| "Pending" can come from the unit (`7F xx 78`) or the head unit (`F0 63 7F 31 78`) | CODE | both are handled, tested |
| A silent unit costs the full 2 s and looks like an absent one | CODE | a unit that never answered is asked twice; one that has answered is asked again after a rest, tested |
| A fault list can arrive cut | CODE | whole records are kept and the list is marked incomplete, tested |
| N57 and N47 engine units refuse most live values as plain `22` (NRC 31) | CAR | those values are read through `F303` |
| An empty `F303` slot may refuse to be cleared | CODE | the read goes on with the define, tested |
| The DSI call `setCommunicationCtrl` (0xC) turns MOST off | CLAIM | never sent |
| A MOST "Notification Set" rebooted a car | CLAIM | neither app sends a Set |
| DSI callbacks run on one thread; a slow handler loses messages, and a send has no timeout | CODE | no file access in callbacks; a blocked send ends the session, tested |
| Two readers in the tunnel at once | EMULATOR | a lock file shared with other apps lets one in at a time |

## Restart loops and the startup guard

| Finding | Tag | What the apps do |
|---|---|---|
| A plugin that crashes at start reboots the head unit every 6 to 40 s | CAR | startup guard: a start that never ran 2 minutes switches the app off at the next load, tested |
| The guard's mark is lost when the unit resets before the file system wrote it | CODE | every mark is followed by `sync()` |
| Constructors of a plugin run before any guard | CODE | the build refuses a page library with a constructor, an unexpected library or no `pluginAppInfo` entry, tested |
| A function switched on after the start was proven is not covered by that proof | CODE | NBT HUD's draw guard: drawing proves itself over 2 minutes, or is switched off at the next start, tested |
| Short wake-ups marked a good install as broken | CAR | once proven, short starts are never counted, tested |
| A USB stick with a kill file stops loading without SSH | EMULATOR | kill files are honoured on both USB ports, tested; whether a stick is mounted early enough in a car is open |
| A plugin that blocks for 20 s in `create()` stalls iDrive's start | CAR | `create()` returns at once; the reader is a process of its own |
| A lock held across iDrive calls froze a page on a split-screen change | CODE | no lock is held across iDrive calls |

## The car

| Finding | Tag | What the apps do |
|---|---|---|
| Polling with the page hidden kept the car awake after locking | CAR | the reader sends only for a fresh request from the visible page (`core/demand.hpp`), tested |
| The test car logged many bus faults after an SSH unlock and app installs; the cause was not found | CAR | ignition guard: nothing is asked unless the engine ran in the last 2 minutes, tested |
| Without REMOTE_HMI coded, iDrive loads no plugin page | CAR | the installer says so |
| Coding TERMINAL_UI left a black screen on several cars | CLAIM | the installer says to leave it as it is |

## The head unit's system

| Finding | Tag | What the apps do |
|---|---|---|
| `/fs/ram3` is RAM, and logs grew by megabytes per drive | CODE | logs are capped at 64 KB plus one old file (`core/logfile.hpp`), tested |
| A dead process's pid file blocked a service until a reboot | CAR | an fcntl lock, which the system drops with the process, tested |
| Another reader keeps the shared lock for 10 to 20 s after its page closed | CAR | the page waits 2 s, then retries, and shows "Reading the car…" until the first reading, tested |
| iDrive restarts while a service runs | CODE | nothing is sent while a known "iDrive is down" marker exists, tested |
| `shutdown` can leave the unit stuck until the battery is disconnected | CLAIM | never used; restart with the installer or the volume button |
| Graphics work outside iDrive crashed the GPU, and once wiped the plugin folder | CAR | the apps draw only with iDrive's own image models; the installer can back up the Plugins folder (**Backup**) |
| The wall clock jumps back an hour about 3 minutes after boot | CAR | only the monotonic clock is used for timing |
| Plugins share iDrive's CPU budget | CAR | one request at a time, 250 ms apart, no busy waiting |
| An installer once ran `rm -rf <slot>/..` | CAR | every command is checked before it is sent, tested |
| Two plugins with one connector id | CODE | the installer refuses, tested |
| iDrive keeps a loaded plugin library open | CODE | uninstall in two steps with a restart between, tested |
| A reader started by hand over SSH cannot find the MOST library | CLAIM | the page starts the reader; by hand, set `LD_LIBRARY_PATH` to `/opt/sys/lib` |

## Still open

1. Does the original NBT pass OBD-II `01` through its tunnel?
2. Do the N57's DPF values and its regeneration state match ISTA?
3. Does a BMW diesel answer the standard DPF PIDs 7A, 7C and 8B, the second sources?
4. Is a USB stick mounted early enough for the kill file to work at boot?

What the first test car answered is in [CAR-LOGS-F15-30D.md](CAR-LOGS-F15-30D.md).
