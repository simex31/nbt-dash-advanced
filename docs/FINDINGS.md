# Known failure modes, and the guard against each

What is known to go wrong with apps on the original NBT head unit, gathered from public projects for the NBT and NBT
Evo (credited in [NOTICE.md](../NOTICE.md)) and from this project's own test car, and what NBT Dash and NBT HUD do about
it.

**Tags:** CAR = seen on a real car; EMULATOR = seen in the emulator; CODE = known only from code or documentation;
CLAIM = reported without a log. "Tested" means a PC test covers the guard.

## The MOST client and the diagnostic tunnel

| Finding | Tag | What the apps do |
|---|---|---|
| The original NBT's server is `MOSTSubSystemIntel.DSYSMOSTServer` interface 4.4 (NBT Evo: 4.5) | CAR | 4.3 is asked for: a server takes clients of its own major version up to its own minor (nbt-aacp; seen on this project's F15 too, 2026-12-30) |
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
| Whether two programs may be registered for the tunnel (06/F0) at once | open | NBT HUD's gearbox reader leaves the tunnel for NBT Dash, whose reader waits until it is gone, tested |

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

## The head-up display

For the colour HUD of a 6WA-full. "F15" is this project's test car, seen on 2026-12-30 with release 0.5.3 (the details are
in [CAR-LOGS-F15-30D.md](CAR-LOGS-F15-30D.md)). "PR 462" is EimisM's work on a 2015 F10 with the original NBT
([nbt-aacp PR 462](https://github.com/valinet/nbt-aacp/pull/462), read on 2026-12-30 and updated from its finished
`nbt_cluster.cpp` diff on 2026-12-31). "PR 387" is EimisM's Android Auto speed-limit PR
([nbt-aacp PR 387](https://github.com/valinet/nbt-aacp/pull/387)). "HUD-Plus" is LeongKY's
[field guide](https://github.com/LeongKY/HUD-Plus/blob/HEAD/docs/F15-Wide-HUD-Field-Guide.md) for an F15 with an NBT **Evo**.

**Areas**

| Finding | Tag | What NBT HUD does |
|---|---|---|
| The areas 15 and 16 are 286 x 150. They confirm shapes and show none | CAR: F15; HUD-Plus the same | area test 1 sends a picture, tested; not yet seen in a car |
| Pictures do show in 15 and 16, next to BMW's street, distance and arrow | CAR: PR 462 | the only way found to draw left of the arrow's area; to be tried on the F15 |
| 15 and 16 begin about 88 px left of the arrow's area and about 36 px above it, and end 34 px too high for the speed's own row | measured on PR 462's drawing | none yet |
| A picture there covers BMW's distance bar; the lower left corner of the area looks cut off | CAR: PR 462's text and photo | none yet: the bar is part of the rpm display |
| 0A and 0B answer 0 x 0, confirm shapes and show none as tested. nbt_cluster's lane row does show there on an F10 | CAR: F15, PR 462 | not used; the reason is not known |
| 08 and 09 answer 0 x 0 and show shapes in the arrow's place, on the right | CAR: F15 | not used: nothing gained over 04 and 05 |
| Nothing drawn left of 0 in 04 and 05 is seen | CAR: F15 | gear B and the dial stand right of the rpm |
| A rpm of four digits with its "rpm" covers about the first 40 of the 207 px of 04 and 05 | estimated from photos of the F15 | the dial begins at 48, gear B at 67: no room to grow to the left |
| `C06` is refused, `215` is confirmed and moves nothing, a picture's `(x, y)` start position is ignored | CAR: PR 462 | none of them is sent (area test 4 removed) |
| No `0x82` area that reaches left of the speed digits (BMW's native `SPEEDLIMIT_INFO` spot) has been found so far: the attempts to move a picture there failed. valinet's note in PR 387 about signs opposite that spot is about a 6WA-extended | CAR: PR 462, PR 387; no full scan yet | area test 3 scans `01..3F` on `82/00` and `15` on `82/02` to look for one on the F15 |
| Unticking SLI in iDrive's HUD menu only hides BMW's icon and opens no area to draw in | CLAIM: no source or log noted | nothing relies on it |

**Pictures (`C05`)**

| Finding | Tag | What NBT HUD does |
|---|---|---|
| "Part 1 of 0" in the header shows nothing on a 6WA; it has to be part 1 of 1 | CAR: PR 462, HUD-Plus | sent so, tested |
| Over about 6 KB on transmission type 0 the cluster answers error `0C`. nbt-aacp uses type 1 for 6WB bitmaps and type 3 (BMW's junction channel) for 6WA-full `0x15` pictures | CAR: nbt-aacp (6WB), PR 462, HUD-Plus | area test 1 uses type 0 (3.4 KB, under 5.8 KB); area test 2 uses type 3 |
| 1.4 KB took 250 to 420 ms, 5.7 KB 830 ms on type 0; an NBT Evo took a new picture every 90 ms at best | CAR: nbt-aacp (6WB), HUD-Plus | area tests 1 and 2 log the time of each picture's answer |
| A picture's error names no area | CAR: nbt-aacp | matched with the oldest picture that waits for its answer, tested |
| Frame 3 (`0x03`, `0x15`/`0x16`) lies *over* Frame 1 (`0x01`), transparent where `A = 0` except a black strip over BMW's bar (`0x13`), so Frame 1's texts and arrows stay visible beside the picture. Bringing Frame 3 up reliably needs both frames (`0x01`, `0x02`, `0x03`), `0x15`/`0x16`, and Frame 3's own `0x0F`, `0x12`, `0x14` hidden for ~1 s (`900 ms`), `C05` on `tx = 3`, then `20E 16 -> 15`, `20E 01 -> 03`, and `204 01 on`. Off and on within ~300 ms left Frame 3 dark. Once up, a new `C05` replaces the old picture directly (an all-clear picture removes it) | CAR: PR 462, HUD-Plus | area test 2 uses this exact sequence (with a 1 s non-blocking wait before swapping) and goes on with the rpm under the picture, tested |

**Colours**

| Finding | Tag | What NBT HUD does |
|---|---|---|
| With the headlights on the HUD turns nearly every shape colour orange, `04`, the one used here, too | CAR: PR 462 | shapes stay in `04` |
| Of the 256 shape colours `07` stays white, `03` and `08` stay dark red, `09` and `0A` stay dark/black, and `0D` is grey by day and dark red with headlights on | CAR: PR 462 | available for a night-stable redline (`03`), dark track (`09`), or white (`07`) in Sport |
| A picture's red and white stayed red and white with the headlights on | CAR: PR 462 | area test 1 has five colours, to see it on the F15 |
| In the cluster itself the numbers give other colours, and none stays white or red at night | CAR: PR 462 | nothing is drawn there |

**Care**

| Finding | Tag | What NBT HUD does |
|---|---|---|
| An area switched off and straight on again can stay dark | CAR: PR 462 | a test ticked again waits 3 s, tested |
| The HUD froze twice, still confirming everything, after areas were added to BMW's layers (`22B`). A restart of the head unit ended the first one | CAR: PR 462 | `22B` is never sent |
| The F15's cluster takes shapes only with a confirmation (error 04 otherwise) | CAR: F15 | it changes over by itself, seen working |
| nbt_cluster and NBT HUD each take the other's confirmed drawing for iDrive's navigation and keep away for 20 s | CODE | a phone's route is seen from its state file. PR 462's `Always` mode (`decoder.speedlimit` = `always` + `/fs/ram3/nbt-aa-speedlimit`) sends only one `C05` per limit change, so it will not trip the 4-in-3 s detector: still open |
| Pictures of others were not counted as drawing | CODE | `C05` counts, four drawings within 3 s as before, tested |

**After the car's start**

| Finding | Tag | What NBT HUD does |
|---|---|---|
| iDrive tells `driving.gear` only when it changes: subscribed in P, the first value came 32 s later with the shift to D | CAR: F15 | the page asks for the current gear until it knows one, up to 60 times, tested. A 6WB car answered after 0.6 s |
| iDrive keeps one handler for each property: `cdsGetPropertyAsync` and `cdsAddPropertyChangedEventHandler` write the same map, so a Get's handler also gets every later change | CODE: `libAppFramework.A.so` | from 0.5.5 to 0.8.1 the Get's handler took no second value, and the HUD stayed at P in a 6WB car. Both use one handler now, tested. The mode had the same fault from 0.7.0 |
| The engine speed comes 45 ms after the page's subscription, and the cluster confirms within 0.25 s, 36 s after the head unit's start | CAR: F15 | the service waits 5 s instead of 20 s, about 25 s after the head unit's start; not yet seen in a car |
| Whether the cluster takes commands that early is not known | open | refused before anything was confirmed: tried again 3 times. A late first answer: the label and the gear are sent again, tested |

## Which cluster

Known from nbt-aacp (`cluster_detect.hpp`, `nbt_cluster.cpp` and its discussions) and, for the 6WA-full, from six starts of this
project's F15 on 2026-12-17. NBT HUD's own recognition (`apps/nbt-hud/cluster.hpp`) has run in one car, a 6WB
([CAR-LOGS-6WB.md](CAR-LOGS-6WB.md)).

| Finding | Tag | What NBT HUD does |
|---|---|---|
| The function list (82/00 function 000) ends in a range from C00 on a 6WA-full, C03 on a 6WA-extended without a HUD, C01 on one with a HUD and on a 6WB | CAR: F15 and others | asked first, tested |
| Area 17 has a size on a 6WB and is refused on a 6WA. The F15 took 3.2 s for it on transmission type 4 | CAR: F15 and others | asked when the list says C01; two Errors or three ErrorAcks are a no, tested |
| A 6WB's HUD is a terminal of its own, 82/02, with its own size of area 17. A retrofit without one answers with the cluster's own size | CAR: nbt-aacp; 309 x 330 and 292 x 185 in this project's 6WB car | the same size or no answer: no HUD, tested |
| Area 15 is 286 x 150 on a 6WA-full. Some refuse it at one start and give it at another | CAR: F15, two F10 | asked up to five times while it draws; only its size proves something, tested |
| A 2014 F15 made for China has the 6WA-full's list, refuses 10, 0D and 13 and uses the 6WA-extended's fields, with the bar on 0B | CAR: one owner | changes over when all three are refused and area 15 is not proven, tested |
| The cluster answers at 0102 in an F25 and an F26; in the F26 another instrument at 0101 says "no such block" | CAR: nbt-aacp | both are asked, tested |
| Three F25 and one F10 refuse every command on transmission type 0 (error 41) and give FFFF for a state word | CAR: nbt-aacp | everything on type 4, texts in UTF-16, at most once a second, tested. Never where a command on type 0 was carried out; a cluster that took type 0 at an earlier start is moved by error 41 only |
| A cluster can still sleep when the head unit starts | CAR: an F25 | asked again with growing pauses, tested |
| State word C01: 0x4000 the HUD is on; 0x0004 the guidance is in the cluster, unless 0x0001 is set | CAR: 6WA-extended, 6WB | believed there. What a 6WA-full answers when asked is not known: there no answer stops the drawing, only an "off" it tells by itself after an "on", tested |
| A 6WA-extended's fields move with the guidance. An F33 tells only the new size (52/00 CFF), no new word | CAR: nbt-aacp | the newer of both counts; nothing is drawn in the cluster, tested |
| A 6WB's HUD shows each shape as it arrives | CAR: F11 | drawn into the area of 1F and 20 that is not seen, tested. That 20 stands in the same place as 1F is taken from its size: both 176 x 116 in the 6WB car |
| A 6WB refuses the bar without confirmation too (error 04) | CAR: 6WB | every command asks for one, also the bar sent while hiding, tested |
| A 6WB HUD's texts reach into the top 28 percent of area 1F | CAR: F10 | the gear and the dial stay below it |
| 04 is white on all of them. The other colour numbers were read on a 6WA-full | CAR: nbt-aacp, PR 462 | Sport has one colour on the other two |

**What a 6WA-full's HUD shows of 04 and 05:** an F11 x 24 to 144 and y 0 to 120; an F10 down to y 115; the F15 the whole dial, to
x 148. Sport now keeps to x 24 to 144 and y 0 to 113. The dial stays as it was.

## D, S or M

iDrive has no value for the lever (see [the car's logs](CAR-LOGS-F15-30D.md)). NBTFoundry's nf-gauges reads two identifiers from
an F36's 8-speed gearbox, unit 18. Neither was asked of the F15 yet, whose gearbox is a GSB231.

| Request | Answer | Values |
|---|---|---|
| `22 DA27` | 6 bytes, the value in the third and fourth | 0 or 3 D, 1 R, 2 N, 4 to 6 the M/S gate, 7 M |
| `22 4423` | 2 bytes | 0 XE, 1 E, 2 S, 3 XS, 8 manual |

D: lever 0 or 3. S: 4 to 6 with program 2 or 3. M: 7, or 4 to 6 with program 0 or 8. Anything else, or another length, shows no
letter, tested.

## The map's speed limit

Looked for with the navigation log on the F15, 2026-12-30, 15 minutes, nothing lost.

| Finding | Tag | What NBT HUD does |
|---|---|---|
| No byte that looks like a limit in the car's block `05/00`, nor in the navigation's messages of up to 12 bytes | CAR | the log still follows both |
| The navigation's device also sends `52/00` 243 (13 bytes) and 27B (31), and `CD/01` 200, 201, 202, 203, 20B and 20F (5 to 45 bytes) | CAR | 0.5.3 logged only their length; now followed up to 48 bytes, text left out, tested |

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
5. Does area test 2's Frame 3 picture (`tx = 3`, 1 s pause, Frame 1 restored) show on the F15, how far left, in which colours, and how fast does `C05` confirm? Does area test 3's scan find any other sized handles?
6. Is the map's speed limit in `52/00` 243 or 27B, or in `CD/01`?
7. Do the numbers 11 and 12 stand for the gears 7 and 8? No drive was fast enough yet.
8. After a start, does the rpm come at about 25 s, and does P show without a shift?
9. Does a phone's route take over the HUD at once? Nobody else drew on the drive of 2026-12-30.
10. Does the gearbox of the F15 answer `22 DA27` and `22 4423`, and do the values match the cluster in D, S and M?
11. What does the F15's cluster answer when asked for its state word C01, with the HUD on and off?
12. Do the 6WA-extended's and the 6WB's HUD show what NBT HUD draws, whole and clear of BMW's texts? A 6WB's shows it; whether whole needs a photo.
13. Does a 6WB's HUD show each new gear when it changes between 1F and 20?

What the cars answered is in [CAR-LOGS-F15-30D.md](CAR-LOGS-F15-30D.md) and [CAR-LOGS-6WB.md](CAR-LOGS-6WB.md).
