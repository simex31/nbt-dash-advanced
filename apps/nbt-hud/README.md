# NBT HUD

The engine speed as a number in the head-up display, with BMW's distance bar as its gauge, the gear and the driving mode, for
F-series BMWs with the original NBT and a head-up display.

![The head-up display of an F15: 690 rpm with its bar above the speed](../../docs/images/car-hud-f15.jpg)

*In a 2014 X5 30d, engine idling.*

| Off, as after a fresh install | Showing the engine speed |
|---|---|
| ![NBT HUD page: off](../../docs/images/emu-hud-off.png) | ![NBT HUD page: showing the engine speed in the HUD](../../docs/images/emu-hud-drawing.png) |

*Its page in the original iDrive, in an [emulator](../../docs/EMULATOR.md). The status on the right was set by hand.*

## Install and use

Install it with the installer as described in the [main README](../../README.md#install); it is independent of NBT Dash.
In a terminal, add `--app nbt-hud`:

```
python installer/nbtdash.py install --app nbt-hud
python installer/nbtdash.py reboot --app nbt-hud      # or hold the volume button for about 30 s
python installer/nbtdash.py hud-on --app nbt-hud      # parked, engine running, no route
python installer/nbtdash.py logs --app nbt-hud        # does EngineSpeed2 come?
python installer/nbtdash.py hud-off --app nbt-hud
python installer/nbtdash.py save-logs --app nbt-hud
python installer/nbtdash.py disable --app nbt-hud     # the service stops at once, the page after a restart
python installer/nbtdash.py uninstall --app nbt-hud   # two steps, with an iDrive restart between
```

After a fresh install the HUD rpm is **off**: the service sends nothing and takes in no messages. The page's checkbox or
`hud-on` switches it on; an update keeps the switch as it was. If the page then stays at "Waiting: no rpm yet" with the
engine running, the car does not send the engine speed, and nothing is drawn.

## Which cluster

Before it draws, NBT HUD asks the instrument cluster what it is. Nothing has to be chosen. **Diagnostics** shows the result
in three lines: the cluster, what it looks like, and its HUD.

| Cluster | Looks like | Drawn on | Tried in a car |
|---|---|---|---|
| 6WA-full | one display under both dials | yes | yes, one F15 (release 0.5.3) |
| 6WA-full China | the same, with other HUD fields | yes | no |
| 6WA-extended with a HUD | the display on the right | yes | **no** |
| 6WB with a HUD | the whole cluster one display | yes | one car, parked in P, layout Large (release 0.8.0) |
| 6WA-extended or 6WB without a HUD | | no: "No HUD in this car" | |
| basic, or no answer | | no: "Cluster not recognised" | |

- While the HUD rpm is off nothing is sent, so nothing is asked: the page then shows the last start's answer, or that the
  cluster is asked once the HUD rpm is switched on.
- The type is kept in the install folder (`cluster`). When the cluster does not answer at a later start, NBT HUD draws by it
  after 1.5 s. Without it, a fresh install draws nothing until the cluster answers.
- A cluster that sleeps is asked again for about two minutes, and again when the engine starts or the HUD rpm is switched on.
- NBT HUD asks for the HUD's state too. On a 6WA-full the answer is only shown on the page and never stops the drawing, as nobody
  has read that cluster's answer yet. Only when the cluster says "off" by itself, after an "on", does NBT HUD stop; it then
  asks once a minute and goes on when the answer is "on". On the other clusters an answer counts as well.
- An empty or unknown answer to the first question is asked again. After three times the same unknown one NBT HUD draws by the type
  of the last start, or nothing.
- After an update from a version before 0.8.0 that had drawn for 2 minutes in this car, a cluster that does not answer is drawn on as a
  6WA-full, as that version did, until it answers.
- On a 6WA-extended nothing is drawn while the cluster shows the guidance in itself and not in the HUD ("Waiting: HUD not
  used"), or does not say where.

## Options

Four entries below the page's status line. A change counts at once and survives an update, but for the two tests in Diagnostics.

- **Layout**: what the HUD shows beside the rpm: **No gear** (default), **Text**, **Large**, **Dial** or **Sport**.
- **Display options**
  - **D, S or M with the gear**: see below.
  - **Max rpm**: the rpm of a full bar, and of Dial's and Sport's scale: 6000 (default), 7000 or 8000.
- **Diagnostics**, with the recognised cluster in its last three lines
  - **Bar with confirmation**, only for a HUD whose bar does not move. It shows what is in use now: when the cluster takes
    the bar only so, it is ticked by itself.
  - **Area test**: for a parked car, to test the wide picture surface (15, 16) and probe remaining HUDTerminal handles
    while the engine speed is shown. The first sends a coloured picture (yellow corners, three white 1s, five colour
    blocks) into 15 and 16 on Frame 1 (`tx = 0`). The second sends a picture (with 2s) into 15 on **`tx = 3`** using the
    Frame 3 overlay sequence from nbt-aacp PR 462 (hides Frame 1, 2, 3 and Frame 3's own 0F/12/14, waits 1 s, swaps
    `16 -> 15` and `01 -> 03`, and shows Frame 1 again underneath; undone on untick). The HUD is empty for that second, then
    the engine speed goes on under the picture. The third runs a read-only `C04` size scan across handles `01..3F` on
    `82/00` plus `15` on `82/02`. The log has the sizes, timings and refusals of each.
    Untick them before a route; a restart of iDrive unticks them too. They do nothing on other clusters than the 6WA-full.
  - **Navigation log**: writes down which messages the head unit's navigation sends, to find the map's speed limit. It only
    listens and needs the engine speed in the HUD switched on. Values that hold for 1.5 s are logged; of messages longer than
    three bytes only those that could be a speed limit or a code, and what reads as text, such as a street name, is left
    out. While driving, let a passenger note the time and the new limit at each change of the sign. `save-logs` fetches it.
    A restart of iDrive unticks it.
- **About**: version, credits and licences.

Before 0.8.1 these were under HUD settings, the layouts and both checkboxes in its Config.

![Drawing of the four HUD options: Text with D4 COMFORT on a line above the rpm, Large with a big 4 beside the rpm, Dial with the 4 in a round rpm dial, both with COMFORT above the rpm, Sport with a bent rev band, the 4 and the driving mode](../../docs/images/hud-gear-designs.png)

*A drawing after photos of an F15's HUD at night, not a photo itself. Place, size and colour can differ in a car.*

| Layout | File value | Shows |
|---|---|---|
| Text | `A` | the gear as text and the driving mode ("D4 COMFORT") on the line above the rpm, where navigation shows the street |
| Large | `B` | the gear number drawn where the navigation arrow stands, the rpm as before, the driving mode on the line above it |
| Dial | `C` | the gear inside a round rpm dial in the arrow's place, the driving mode on the line above the rpm; BMW's bar is hidden meanwhile |
| Sport | `D` | an M-style bent rev band with scale numbers, large gear, and live driving mode (`driving.mode`, hidden when unknown) in the arrow's place; BMW's bar and rpm texts are hidden meanwhile |

The driving mode is left out while iDrive does not say it.

**D, S or M with the gear** is off at first. iDrive has no value for the gear lever, so the gearbox is asked for it (two read-only
requests to an 8-speed, known from an F36). The letter stands before the gear, in Dial below it, and only with a forward gear.

- Not known, or older than 5 s: no letter. Text then shows "4"; with the option off it shows "D4" for every forward gear, as before.
- It is asked for about every 1.5 s, only while the HUD shows a forward gear with the engine running.
- NBT Dash reads through the same tunnel, and whether both may be connected to it at once is not known. So NBT HUD's reader leaves the
  tunnel as soon as NBT Dash's page asks for values; NBT Dash's reader waits for that, 1 s at most. The letter comes back about
  5 s after NBT Dash's reader has ended, which is 10 s after its page closed.
- The same holds for other apps that take the shared lock, but those do not wait: one that starts during a request of about 60 ms
  finds the tunnel taken and tries again by its own rule.
- When the MOST connection is lost it tries again after 30 s, 1, 2 and 5 minutes.
- With the HUD rpm off it sends nothing and is not connected.
- A gearbox that refuses three times in a row, or does not answer six times, is left alone until the next start or until the option is
  ticked again. One that only leaves the shift program unanswered six times is still asked for the lever: D and M stay, and there is no
  letter in the M/S gate. `save-logs` fetches `nbthud-lever.log` with the raw answers.

**Service options**, one line in `/var/opt/hmi/data/rw/Plugins/NbtHud/options`, read when the service starts:

- `--max-rpm N`: a full bar, while nothing is chosen under Max rpm.
- `--get-rpm`: ask for the engine speed when it has not come by itself for 30 s (a read-only Get, at most 3).
- `--guidance-active`: also tell the cluster "route guidance active" while drawing. Try it only if the HUD stays empty.

## How it works

| Part | What it does |
|---|---|
| `libNbtHud.so`, the page | an iDrive plugin under Vehicle information; shows the service's state and switches the HUD rpm |
| `nbt_hud`, the service | started by the plugin once per boot; while switched on, listens on MOST and writes into the HUD |
| `nbt_hud --lever` | started by the plugin while D, S or M is ticked; asks the gearbox. A hang or fault in it does not reach the HUD |

The service is a process of its own, so a fault in it cannot stop iDrive. It ends at once when the app is switched off or
uninstalled, when a USB stick with `disable_nbthud.txt` is plugged in, or when iDrive goes away.

**Engine speed.** The car sends it on MOST (05/00, function 0x0CD0): two bytes, big endian, quarter rpm, about 10 times a
second, but only while something in iDrive wants it. So the page subscribes to iDrive's `engine.RPMSpeed` once the HUD rpm
is on.

**Confirmation.** Without "Bar with confirmation" the bar and the drawn gear go out as commands without an answer, so
that a phone's arrows are not held up. An F15's cluster refused that form (error 04). The service then sends them with
confirmation until the next start; the checkbox is then ticked and cannot be unticked, and the lines below it say why.
Texts, so gear A and the rpm's number too, always go out with a confirmation: nbt_cluster does not count those as drawing.

**Drawing.** The rpm goes into the fields BMW's navigation uses; on a 6WA-full distance (0x10), its unit (0x0D) and the distance bar
(0x13). The others' are in `cluster.hpp`. The number is rounded to 10 rpm and updated at most every 200 ms. The fields are made visible again every 3 s,
in case a Check Control message hid them.

**After the car's start** the service waits 5 s from its own start (about 17 s after the head unit's on the F15), then
listens for 3 s and draws once it hears the engine speed. When the cluster refuses everything before it ever confirmed a
command, it is tried again three times, 5 s apart. The page asks iDrive for the current gear until it knows one, for up to 8 minutes.

**Off.** The service opens its MOST connection when the HUD rpm is first switched on. Switched off again, it hides its
fields and drops every message unread; the connection itself goes with the next restart. After each switch on it listens
for 3 s before it draws, to see whether somebody else does.

**Stepping aside.** The service sends nothing while

- the phone guides, and for 5 s after it
- iDrive's navigation or a phone app draws into the HUD, and for 20 s after its last drawing
- iDrive restarts, or the engine speed is older than 1 s
- the cluster refused 5 commands in a row; once it had confirmed any, until the HUD rpm is switched off and on again, or the next start

When a route starts, its fields are hidden after 3 s, and only if nobody else drew into them.

**The page's status.** "Shown in the HUD" means the cluster confirms the commands. After 5 s without a confirmation the page says
"No answer from the HUD", and the service keeps drawing.

**Another cluster.** What was proven on one kind of cluster says nothing about another: when the type changes, every draw
guard starts anew.

**Draw guard.** The startup guard only proves the app's start, so drawing proves itself too: `draw-attempt` is written
before the first command, and `draw-proven` after 2 minutes of drawing. If the head unit or the car goes off before
that, the HUD rpm is off at the next start; switch it on again for one more try. Large (B), Dial (C) and Sport (D)
each have a guard of their own that works the same way (`gear-`, `dial-` and `sport-attempt`). If `draw-attempt` cannot be written, nothing is drawn and the HUD rpm is switched off.

**Dial (C) and Sport (D).** Dial has 12 segments and Sport has 20 fill steps up to Max rpm. Both are redrawn only
when the step or the gear changes and the send queue is empty: Dial up to about twice a second, Sport about once. If the cluster refuses their
shapes twice, BMW's bar (and rpm text for Sport) comes back until the HUD rpm is switched off and on again, or the next
start.

## Reading the log

```
   41.230 nbt_hud start pid=123456, the installed service
   90.003 HUD rpm switched on
   90.102 MOST link: up
   90.233 05/00 CD0 first heard: from 3002 to 200C, 2 bytes: 0C B0 (EngineSpeed2)
   93.010 HUD: drawing
   93.120 the cluster answers our commands
  100.240 05/00 in 10 s: EngineSpeed2 100 (10.0/s) rpm 790..2310 last 812; CA1 10.0/s; ...
```

- `no EngineSpeed2` with the engine running: the car does not send it. Look for `CDS engine.RPMSpeed subscribed` in the
  page's log, then try `--get-rpm`.
- `with confirmation from now on`: the cluster refused the bar or the drawn gear without confirmation (see above).
- `the cluster has not answered our commands for 5 s`: look at the HUD. If it is empty, try `--guidance-active`; the
  cluster may also be one without these fields.

Over SSH: `cat /fs/ram3/nbthud.log` and `cat /fs/ram3/nbthud-status`.

## Known limits

- The 6WA-extended and D, S or M have not been tried in a car. The 6WB was, but [only parked](../../docs/CAR-LOGS-6WB.md).
- Sport is drawn in one colour on those two: only the HUD's white is known there.
- Three F25 and one F10 take commands only on MOST transmission type 4. They get them so, once a second at most.
- With "Bar with confirmation" ticked, or on a cluster that takes the bar only so, a CarPlay route's arrows can come up to
  20 s late.
- The drawn gear and the dial can only stand right of the rpm on a 6WA-full: the arrow's drawing area does not reach further left.
- When a route starts, the last rpm can stand still for up to 3 s.
- Gear B and C stand where the arrow does. Whether something of them stays beside a route's first arrow was not tried.
- Gears 7 and 8 follow from the pattern of the lower ones and were not seen yet: no drive so far was fast enough.
- Shapes cannot be drawn further left than the arrow's area. A picture may be: see
  [the findings](../../docs/FINDINGS.md#the-head-up-display).

## Build

`python apps/nbt-hud/build.py`, with the setup in [docs/BUILD.md](../../docs/BUILD.md).

| File | What |
|---|---|
| `hud.hpp`, `dial.hpp`, `sport.hpp`, `gear.hpp`, `bar_rpm.hpp`, `messages.hpp` | the service's logic |
| `cluster.hpp`, `cluster_store.hpp` | which cluster this is, its fields, and the file that keeps it |
| `lever.hpp`, `lever_main.hpp` | D, S or M from the gearbox |
| `draw_guard.hpp` | the draw guard |
| `area_test.hpp` | what Diagnostics > Area test draws |
| `picture.hpp` | a picture in the cluster's format, and the one Area test 1 sends |
| `nav_log.hpp` | what Diagnostics > Navigation log writes down |
| `main.cpp` | the service on the head unit: MOST client, threads, files and log |
| `page/`, `panel/layout.py` | the iDrive page and its pictures |
| `codes.hpp`, `ram_files.h` | status codes and file names both parts share |

`tools/hud_preview.sh` draws the layouts on each HUD. The tests are `tests/test_hud.cpp`, `tests/test_hud_cluster.cpp`, `tests/test_hud_lever.cpp`, `tests/test_hud_lever_process.py`, `tests/test_hud_page_host.cpp` and `tests/test_hud_install.py`.
