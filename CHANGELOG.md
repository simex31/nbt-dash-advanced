# Changelog

Versions are `major.minor.patch`: major for changes that need your attention when updating, minor for new features,
patch for fixes.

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
