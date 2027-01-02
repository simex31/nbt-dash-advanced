# NBT Dash and NBT HUD

![NBT Dash on the head unit's screen and NBT HUD's gear and engine speed in the head-up display above it](docs/images/feature.png)

*Illustration, with NBT Dash's real Engine screen. Photo and screenshots are below.*

> [!WARNING]
> **Unofficial, experimental hobby project. No warranty. Use at your own risk.** It changes software in your car's head
> unit, which can stop working. Read the [disclaimer](#disclaimer-and-limitation-of-liability) before you install
> anything.

Two apps for **F-series BMWs with the original NBT head unit** (iDrive 4), with one installer:

- **NBT Dash**: a dashboard and an engine and gearbox fault code reader. It asks the control units which they are and
  loads the matching values, so one app covers N47, N57, B47, N55, N20, V8 and M engines. It only reads.
- **NBT HUD**: the engine speed, the gear and the driving mode in BMW's own head-up display. It finds out which
  instrument cluster the car has (6WA-full, 6WA-extended or 6WB).

Not for NBT Evo, CIC or later iDrive.

> **Status: pre-release.** The current release is [0.8.2](../../releases/tag/v0.8.2). NBT Dash 0.2.0 and NBT HUD
> 0.5.3 have run in a 2014 X5 30d (F15) with a 6WA-full cluster, and NBT HUD 0.8.0 in a car with a 6WB, parked. What else later versions
> add has not been tried in a car. Other cars, engines and clusters have not been tested. Use it at your own risk.

## Screenshots

The iDrive pictures come from the original iDrive in an [emulator](docs/EMULATOR.md) with a simulated X5 30d; their
values and fault codes are made up.

### NBT Dash

| Engine | Fault codes |
|---|---|
| ![Engine: coolant on a dial, nine more values with a ring gauge and an icon each](docs/images/emu-diesel.png) | ![Engine and gearbox fault codes with their state, and how many there are](docs/images/emu-faults.png) |

| DPF | Fault list |
|---|---|
| ![DPF: the soot on a dial and in a drawing of the filter, with pressure, distance and exhaust temperature](docs/images/emu-dpf.png) | ![Fault list with a heading per unit and each code's state](docs/images/emu-fault-list.png) |

<details>
<summary>Split screen, one code in detail, and the menu</summary>

| Engine, split screen | Fault codes, split screen |
|---|---|
| ![The Engine screen in the split screen](docs/images/emu-diesel-split.png) | ![Fault codes in the split screen](docs/images/emu-faults-split.png) |

| One code in detail | Vehicle information menu |
|---|---|
| ![Detail of one fault code with its status bits in words](docs/images/emu-fault-detail.png) | ![NBT HUD and NBT Dash in iDrive's Vehicle information menu](docs/images/emu-menu.png) |

</details>

### NBT HUD

![The head-up display of an F15: 690 rpm with its bar above the speed](docs/images/car-hud-f15.jpg)

*In the car, engine idling, without a gear.*

**HUD options**, chosen on the page under Layout:

![Drawing of the four HUD options: Text with D4 COMFORT on a line above the rpm, Large with a big 4 beside the rpm, Dial with the 4 in a round rpm dial, both with COMFORT above the rpm, Sport with a bent rev band, the 4 and the driving mode](docs/images/hud-gear-designs.png)

*A drawing. Place, size and colours can differ in a car.*

![Illustration of Sport over the road: the speed limit, 68 km/h, the rev band at 3000 rpm, gear 3 and SPORT+](docs/images/hud-sport.webp)

*Illustration of Sport as it was before 0.8.0; it is smaller now. It has not been tried in a car yet.*

| Off, as after a fresh install | Showing the engine speed * |
|---|---|
| ![NBT HUD page: off](docs/images/emu-hud-off.png) | ![NBT HUD page: showing the engine speed in the HUD](docs/images/emu-hud-drawing.png) |

\* Status set by hand, as no cluster answers in the emulator.

### Installer

![The installer window on its NBT Dash tab](docs/images/installer-app.png)

NBT Dash and NBT HUD each have a tab. A tab shows the buttons that work for its app.

## Install

You need SSH access to the head unit, an ENET cable and REMOTE_HMI coded (without it iDrive shows no plugin page).
Park the car, connect the cable and switch the ignition on.

1. Download `NBT-Dash-Installer-<version>.exe` from [Releases](../../releases) and start it. Python and both apps are
   inside. It is not signed, so Windows SmartScreen may warn.
2. Open the **NBT Dash** or **NBT HUD** tab and press **Check**. Every button acts on the open tab's app only.
3. NBT Dash: press **First read**. It runs the reader once from RAM with nothing installed and saves what your car
   answers on the laptop.
4. Press **Install**, then **Reboot head unit** (or hold the volume button for about 30 s). Leave the head unit on for
   at least 3 minutes after this first start.
5. NBT HUD: open **Show logs**, and press **HUD rpm on** only once the log shows `EngineSpeed2`. The first time it
   draws, keep the engine running for 2 minutes.

The apps are in iDrive under **Vehicle information**.

**macOS, Linux or the terminal:** use the release's `-python.zip` (Python 3 with Tk):

```sh
python3 -m pip install -r requirements.txt
python3 nbtdash_app.py                      # the same window
python3 nbtdash.py check                    # or in the terminal; add --app nbt-hud for NBT HUD
```

**Remove or switch off:** **Uninstall** works in two steps around an iDrive restart. Without a laptop, a USB stick with
a file named `disable_nbtdash.txt` or `disable_nbthud.txt` keeps the app from loading.

**What it touches:** only the app's own folder under `/var/opt/hmi/data/rw/Plugins`. The installer
verifies every upload and asks before every change. **Backup** saves a copy of the whole Plugins folder when you press
it; an install makes none by itself. Backups and logs go to `NBT Dash` in your home folder. The password is only kept if
you tick "Remember on this computer" (`~/.nbtdash/password`). The head unit's SSH key is kept next to it, in
`known_hosts`, and the installer asks before it signs in to a head unit whose key has changed.

## Use

**NBT Dash** has a toolbar button per screen:

- **Engine**: up to ten values. The gauges turn amber, then red, near a value's limit.
- **Fault codes**: engine and gearbox codes. Press the button again for the full list with descriptions, and a code for
  its details. "No fault codes" is only shown when a unit's whole reply came; otherwise it says why.
- **DPF** (diesels): soot, pressure, distance since the last regeneration, exhaust temperature and regeneration.

The controller's **OPTION** button opens the settings: which values are shown, the version and licences, and a
Developer page with the reader's log and a head unit reboot.

**NBT HUD** has a checkbox that switches the HUD rpm on and off, and a line with its state. Below
them are Layout (the gear display), Display options (D, S or M, the bar's range), Diagnostics (with the recognised cluster) and About. See [apps/nbt-hud/README.md](apps/nbt-hud/README.md).

**Fault codes on the laptop:** `python installer/nbtdash.py faults` prints the last scan with descriptions. It reads the
head unit's RAM, so nothing is sent to a control unit.

**Logs** live in the head unit's RAM and are lost when it restarts. Use **Save logs** first.

## Safety

- **Read only.** NBT Dash can only send `22` (read identifier), `19 02` (read fault codes), `01` (standard OBD-II
  values) and the two `2C F303` requests that define a dynamic read. Everything else, clearing fault codes included, is
  refused in one place (`core/tunnel.hpp`) and tested.
- **NBT HUD sends nothing and reads nothing from the car while the HUD rpm is off**, its gearbox reader included. Switched on, it asks the cluster which one it is, writes
  only the HUD's navigation fields and steps aside when the phone or iDrive guides. With "D, S or M" ticked, off at first, it also
  sends the gearbox two kinds of `22` request.
- **Startup guard.** If a first start does not last 2 minutes, or iDrive restarts within the same boot, the app is
  switched off at the next load. This stops a restart loop.
- **Checked commands.** The installer refuses any command that would change something outside the app's own places.

The failure modes behind these rules are in [docs/FINDINGS.md](docs/FINDINGS.md).

## Try it on a PC

Needs a C++11 compiler (g++ or clang++) and Python 3 with Pillow; no car and no head unit files.

```sh
tools/run_tests.sh           # all PC tests
tools/preview.sh f15-30d     # the reader against a simulated car: f10-520d, f30-328i, f15-50i, unknown
tools/hu_preview.sh          # both apps' head unit pages, drawn to build/preview/
tools/hud_preview.sh         # NBT HUD's layouts on each kind of head-up display
```

## Repository

| Folder | Contents |
|---|---|
| `apps/nbt-dash/` | the dashboard: reader, iDrive page, page layout and build |
| `apps/nbt-hud/` | the head-up display app: service, iDrive page, page layout and build |
| `core/` | reader logic: tunnel frames, request filter, car detection, fault codes, value files |
| `profiles/` | control unit index and one value file per engine and gearbox family |
| `installer/` | the installer for both apps, as a window and in the terminal |
| `platform/` | iDrive page framework, startup guard and MOST client |
| `sim/`, `preview/` | simulated cars and screen previews |
| `tests/`, `tools/` | PC tests, build tools and the emulator helper |

| Document | Contents |
|---|---|
| [SUPPORT.md](docs/SUPPORT.md) | supported engines and gearboxes, and how sure each value is |
| [DESIGN.md](docs/DESIGN.md) | how the apps read the car, and the rules they follow |
| [FINDINGS.md](docs/FINDINGS.md) | known failure modes on the NBT and the guard against each |
| [CAR-LOGS-F15-30D.md](docs/CAR-LOGS-F15-30D.md) | what the logs of the first test car show |
| [CAR-LOGS-6WB.md](docs/CAR-LOGS-6WB.md) | what the logs of the first car with a 6WB cluster show |
| [BUILD.md](docs/BUILD.md) | building the apps and making a release |
| [EMULATOR.md](docs/EMULATOR.md) | running both apps in the original iDrive on a PC |
| [CHANGELOG.md](CHANGELOG.md) | what changed in each version |

## Disclaimer and limitation of liability

**This is an unofficial, experimental project. By installing or using it, you accept that you do so entirely at your own
risk.**

- **Not a BMW product.** This project is not affiliated with, authorised, sponsored or endorsed by BMW AG. BMW and iDrive
  are trademarks of BMW AG, used here only to say what the software works with.
- **No warranty.** The software and its documentation are provided "as is", without warranty of any kind, express or
  implied, including merchantability, fitness for a particular purpose, accuracy and non-infringement.
- **It can cause damage.** Unlocking, coding or changing a head unit can make it unstable or unusable, cause fault codes,
  lose data or settings, drain the battery, and affect your warranty, insurance or the car's approval for the road. The
  safeguards described here reduce these risks; they do not remove them.
- **Do not rely on what it shows.** Values, warnings and fault codes can be wrong, late or missing. They do not replace
  the car's own instruments and warnings, or a diagnosis by a qualified workshop.
- **Drive safely.** Install, set up and test only while parked. Do not operate the apps while driving, and switch them
  off if they distract you or cover something you need to see.
- **Your responsibility.** You decide whether the software suits your car and whether its use is legal where you live
  and drive. Use it only on a car you own or have permission to change.
- **Limitation of liability.** To the maximum extent permitted by law, the authors, contributors and copyright holders
  are not liable for any claim or damage, direct, indirect, incidental, special or consequential, arising from the
  software, its documentation, or their use or inability to be used. This includes damage to vehicles or equipment,
  repair costs, loss of data or use, accidents and injury.

Nothing here excludes liability that cannot be excluded by law. This section adds no restrictions to the licences below;
their own warranty and liability terms apply too (GPL-3.0, sections 15 to 17).

If you do not agree, do not install or use this software.

## Credits

Built by [simex31](https://github.com/simex31), on the work of:

- [Kammelleon](https://github.com/Kammelleon) (Kamil Bugla), myNBT-iD4-Apps: the iDrive page framework, engine
  identifiers and fault descriptions
- [cosminr86](https://github.com/cosminr86), f10-idrive-dashboard: the reader's MOST link and the F10's identifiers
- [valinet](https://github.com/valinet) (Valentin Radu), nbt-aacp: the head unit reset and the restart guards
- [JayJay3071](https://github.com/JayJay3071), nbt-android-auto: the MOST client's port and fault descriptions
- [ghreyy59](https://github.com/ghreyy59), nbt-aacp fork
- nanaisu, NBT-AAD ([Supra-iDrive6-Android-Auto](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)): the original
  MOST client
- [biofotis](https://github.com/biofotis), nbt-android-auto fork: fault descriptions
- [bryanmishkin](https://github.com/bryanmishkin), supra-native-hud: the engine speed message
- [inotbarnacle](https://github.com/inotbarnacle), iDriveDeck, and [CalgonDD](https://github.com/CalgonDD),
  Custom-ID6-Apps: control unit identifiers (facts only, no code)
- [DAviS0d](https://github.com/DAviS0d), [BMW-NBT-Emulator](https://github.com/DAviS0d/BMW-NBT-Emulator): the emulator
  used for testing

What was taken from each project is listed in [NOTICE.md](NOTICE.md).

## Licence

The code is [GPL-3.0-only](LICENSE-GPL-3.0.txt), with the additional terms in [NOTICE.md](NOTICE.md). The MOST client in
`platform/most-dsi/` is under the [PolyForm Noncommercial License 1.0.0](LICENSE-PolyForm-Noncommercial-1.0.0.md), so
builds of the apps are for **noncommercial use only**.
