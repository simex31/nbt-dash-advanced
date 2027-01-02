# Changelog

Versions are `major.minor.patch`: major for changes that need your attention when updating, minor for new features,
patch for fixes.

## 0.8.2 - 2027-01-02

The gear in the HUD no longer stays at P. Tested on a PC and in the emulator, not tried in a car yet.

### NBT HUD

- The gear and the driving mode follow every change again. Since 0.5.5 the gear, and since 0.7.0 the mode, could stay at the
  first value after a start, in every layout and on every cluster
- 6WB: the HUD's fields are no longer hidden and shown again right after the first drawing
- 6WB: the bar is never sent without confirmation, which the cluster refused once at the start

### Documentation

- docs/CAR-LOGS-6WB.md: what the logs of the first car with a 6WB show. 0.8.0 recognised it and drew into its HUD

## 0.8.1 - 2027-01-01

NBT HUD's menu in a new order. Tested on a PC and in the emulator, not tried in a car yet.

### NBT HUD

- HUD settings and its Config are gone. The page now has four entries: Layout, Display options, Diagnostics and About
- Layout: No gear, Text, Large, Dial or Sport, one level higher than before
- Display options: D, S or M with the gear, and Max rpm, which was Bar max rpm
- Diagnostics: Bar with confirmation, Area test, Navigation log and which cluster was recognised
- What was chosen before the update stays chosen
- The cluster's lines say "Stopped" for a stopped service, no longer "Service not running"

## 0.8.0 - 2027-01-01

NBT HUD asks which instrument cluster the car has, and draws on the head-up displays of three kinds. Tested on a PC only: the
6WA-extended, the 6WB, and D, S or M have not been tried in a car, nor has this version in any.

### NBT HUD

- Before it draws, NBT HUD asks the cluster what it is: 6WA-full, 6WA-extended or 6WB, and whether it has a HUD. There is
  nothing to choose. HUD settings shows what was found
- The 6WA-extended's and the 6WB's HUD show the engine speed and all four layouts. A car without a HUD gets nothing drawn, and the
  page says so
- A 6WA-full gets the same commands as from 0.7.3, but for the questions and Sport
- Sport fits into the part of the area that a HUD shows; its right and lower edge were likely cut off
- Config: D, S or M with the gear, read from the gearbox. Off at first. It lets NBT Dash read first and leaves
  the tunnel for it
- When a fresh install gets no answer from a cluster, nothing is drawn. It used to draw all the same. Where an older
  version had drawn for 2 minutes, it still is

### NBT Dash

- Its reader waits up to 1 s for NBT HUD's gearbox reader to leave the tunnel. Nothing changes without D, S or M ticked

### Documentation

- docs/FINDINGS.md: how the clusters are told apart, their fields, and the lever in the gearbox
- tools/hud_preview.sh draws the layouts on each HUD on a PC

## 0.7.3 - 2026-12-31

The driving mode in every HUD layout. Tested on a PC and in the emulator, not tried in a car yet.

### NBT HUD

- Text, Large and Dial show the driving mode on the line above the rpm, Text together with the gear ("D4 COMFORT"). It is
  left out while iDrive does not say it. No gear stays as it was
- The mode an F15 starts in is called COMFORT; Sport would have shown BASIC

### Documentation

- README: the drawing of the four HUD layouts shows the driving mode
- docs/CAR-LOGS-F15-30D.md: what is known of the driving mode's numbers, and why D and S cannot be told apart yet

## 0.7.2 - 2026-12-31

The HUD's area tests, for a parked car. Tested on a PC and in the emulator, not tried in a car yet.

### NBT HUD

- Area test 2 shows its picture the way that worked in another BMW: the HUD is empty for a second, then the picture lies over
  the engine speed, which goes on under it
- Area test 2 clears up after itself when a route starts, somebody else draws or the link is lost in the middle of it, so
  that the HUD does not stay dark
- Area test 4, a picture further left, is gone: the cluster ignores where a picture is asked to start

### Documentation

- docs/FINDINGS.md: how the frame over the arrows is shown, and which colours stay the same with the headlights on

## 0.7.1 - 2026-12-31

Fixes for Sport and for route starts. Tested on a PC and in the emulator, not tried in a car yet.

### NBT HUD

- Sport: the rev band bends in a curve, and its numbers and letters are drawn without lines that touch themselves
- A phone's route that starts while Dial or Sport is being drawn: the rest of the drawing is given up, so that it no longer
  wipes the first arrow or stands beside it
- With the HUD switched off in iDrive, nothing is drawn, and the page says so. The cluster's message for it is known from
  other cars and was not seen in the F15 yet
- The gear and the driving mode are read from iDrive's answer by name

## 0.7.0 - 2026-12-30

A new HUD layout, Sport. Tested on a PC and in the emulator, not tried in a car yet.

### NBT HUD

- Config: a fourth layout, Sport: a bent rev band with its scale, the gear and the driving mode, in the place of BMW's bar
  and the rpm's number. The driving mode is left out while iDrive does not say it
- The layouts are now called Text, Large, Dial and Sport. A choice made before stays
- Sport has a draw guard of its own: when its first 2 minutes of drawing are cut short, it is switched off at the next start
- When the cluster refuses the shapes of Dial or Sport, the other one can still be used
- Area test: four new tests of the HUD's wide picture area, for a parked car: a picture beside the texts, a picture on a
  frame of its own, a list of all areas' sizes, and a picture further left
- The findings of the area tests of 0.5.3 in an F15 are in docs/CAR-LOGS-F15-30D.md

### Installer

- The reboot's warning names the HUD layout that is not proven yet

### Documentation

- README: a drawing of the four HUD layouts, and an illustration of Sport

## 0.6.0 - 2026-12-30

Mostly fixes for rare failures, in both apps and the installer. Not tried in a car yet.

### NBT Dash

- B37/B47/B57 engine file: the battery's charge comes from the engine unit when iDrive gives none. From BMW's tables, not
  read on a car. Lambda is no longer read, as no screen shows it
- The fault list stays when the control units have to be asked again who they are
- A second copy of a refusal, or an answer that comes before its request was reported as sent, no longer ends the reading
- A V8's second engine unit that was not asked yet no longer counts as answering
- DPF values that the engine unit marks as not supported are not shown
- The Developer page finds the running reader also when its log is long, and shows the log's newest lines

### NBT HUD

- The phone's guidance is still seen when the head unit's clock is set back
- An error of the cluster is matched with the command it answers, and errors to other apps' commands are not counted as ours
- When the draw guard's mark cannot be written, the HUD rpm is switched off, and the page shows it
- A full send queue stops the service at once
- The engine speed goes on when the receiver it was counted for gets no more messages

### Both apps

- Writing to flash and starting a program no longer hold up iDrive's own calls
- Tasks for iDrive are not queued twice while it is busy, and one that a clock change holds back is passed by a spare
- Memory that iDrive's library allocates for a message is freed
- A failed start leaves no mark that would switch the app off at the next one
- The head unit's reboot ignores answers of other control units and has an overall time limit

### Installer

- Check wants an original NBT (its video player's file) and a Plugins folder that can be written
- Install removes files of the last version that the new one no longer has
- A damaged manifest is named, and uninstall still works with it. Enable refuses while an uninstall is unfinished
- A connection that breaks in the middle of a command is reported as such
- Stricter checks of every command, file name and file mode before anything is sent
- The saved password's file is always a new one that only you can read
- Installing paramiko no longer freezes the window, and no console windows flash up on Windows

## 0.5.5 - 2026-12-30

Gear A, B and C of 0.5.0 were seen in an F15 on 2026-12-30, each as intended.

### NBT HUD

- Area test 1 sends a coloured picture in place of shapes: the F15's cluster accepted the shapes there and showed none
- Pictures drawn by others count as somebody else drawing in the HUD, as shapes, bars and arrows already did
- The navigation log follows the navigation's longer messages (up to 48 bytes) and its second block, where the map's speed
  limit may be. Text such as street names still stays out. Its summary line has the clock's time
- Config: "Bar with confirmation" shows what is in use now. It is ticked by itself when the cluster takes the bar and the
  drawn gear only so, as the F15's does, and the lines below it say whether it was chosen or came by itself
- After the car's start the rpm comes about 15 s sooner: the service waits 5 s for iDrive's start instead of 20 s. When the
  cluster is not ready by then, it is tried again by itself
- The gear shows in P too, before the first shift: the page asks iDrive for the gear that stands, for up to
  8 minutes
- What the first drive with 0.5.3 showed is in the documentation

## 0.5.4 - 2026-12-30

### NBT Dash

- V8 with two engine units: the second unit's fault codes count on the dashboard and the fault screen, and "no fault
  codes" needs both units' whole replies. Before, only the text list showed the second unit

### Installer

- Install no longer backs up the Plugins folder by itself; press Backup when you want one
- The tabs are locked while an action runs, so it cannot end up on the other app
- After an interrupted install, Uninstall knows the app's files and removes them, in two steps while iDrive has the app
  loaded
- A wrong password is named as such; the terminal asks for it again
- The end of a command's output is always waited for: a backup can no longer skip a file unnoticed
- The head unit's SSH key is remembered, and a changed one is asked about before the password is sent

## 0.5.3 - 2026-12-29

### Installer

- A new look, with a tab each for NBT Dash and NBT HUD in place of the two radio buttons
- Each tab shows only the buttons that work for its app; before, the others were greyed out
- The state is coloured, a bar moves while an action runs, and the log marks errors in red
- What the buttons do has not changed

## 0.5.2 - 2026-12-29

### Reboot head unit

- A diagnosis answer one or two bytes too long for the reboot program's buffer is refused; it was written past the
  buffer's end. The head unit's usual answer is a few bytes long

### Tests

- New: the reboot's frames, and the joining of long MOST messages. Nothing else in the apps changes

## 0.5.1 - 2026-12-29

### NBT HUD

- New in HUD settings: Navigation log, off until ticked. It writes down which messages the head unit's navigation sends,
  to find out whether the map's speed limit is among them. It only listens, leaves out text such as street names, and is
  unticked at every restart. Nothing else changes

### Installer

- Saving the logs also fetches the navigation log

## 0.5.0 - 2026-12-29

The HUD fixes come from a drive with an F15 and were checked in the emulator; they have not run in a car yet.

### NBT HUD

- The engine speed shows without NBT Dash having been opened first
- The bar and the drawn gear no longer stop while "Bar with confirmation" is unticked: when the cluster refuses them,
  they are sent with a confirmation by themselves
- The drawn gear shows at once, not only after the first gear change
- Gear A: the gear stands on the line above the engine speed, which is no longer cut off from 1000 rpm on
- Gear C: the rpm dial stands further right, clear of BMW's bar and text
- New in HUD settings: Area test, for a parked car. Its four checkboxes draw numbers into other parts of the HUD, to find
  out where there is room; the log has the answers. They are unticked at every restart
- After a refusal, switching the HUD rpm off and on tries again; before, only a restart of the head unit did
- On a slow bus the newest engine speed is shown, not a queue of old ones

### Both apps

- Work on head units whose MOST server is version 4.3; NBT HUD needed 4.4 before
- NBT HUD no longer uses any file of NBT Dash

### NBT Dash

- The page reads the fault memory's file only after a new scan, not three times a second

## 0.4.0 - 2026-12-28

### NBT HUD

- The page is a list page as BMW's own, with the controller's arrows: a checkbox switches the HUD rpm, a line below it
  says what the service is doing
- HUD settings is an entry on the page, no longer behind the OPTION button
- Unticked is off: no MOST connection before the HUD rpm is first switched on, and no message is read while it is off
- The page shows a change of the service's state at once

## 0.3.0 - 2026-12-28

### NBT HUD

- Config has a "No gear" entry, ticked while no gear display is chosen; pressing the ticked gear keeps it

## 0.2.0 - 2026-12-28

First public release. Both apps are pre-release software and have run in one car, a 2014 X5 30d (F15).

### NBT Dash

- Engine screen with up to ten values, picked for the engine and gearbox found in the car
- Engine and gearbox fault codes with descriptions; read only, nothing can be cleared
- DPF screen for diesels: soot, pressure, distance since the last regeneration, exhaust temperature and regeneration
- Settings, version and a Developer page behind iDrive's OPTION button

### NBT HUD

- Engine speed in the head-up display, as a number with BMW's distance bar
- Optional gear display in three designs, one of them a round rpm dial
- Steps aside for route guidance from the phone or iDrive

### Installer

- One installer for both apps, as a window or in the terminal, with backup, verified uploads, logs and uninstall
- First read: tries NBT Dash's reader once without installing anything
