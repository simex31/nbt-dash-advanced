# Changelog

Versions are `major.minor.patch`: major for changes that need your attention when updating, minor for new features,
patch for fixes.

## 0.4.1 - 2026-12-28

### NBT HUD

- The bar shows again: it is sent with a confirmation 5 times a second, as in the first version. The F15's cluster drew
  no bar sent without one. A CarPlay route's arrows can come up to 20 s late, as then
- "Bar with confirmation" is gone from HUD settings > Config, as it is no longer needed
- Gear A: from 1000 rpm on, the small rpm beside the gear shows thousands with one decimal ("D4 1.5" is 1500 rpm), as
  that field holds three characters
- Gear C: the rpm dial is smaller, so its right side is no longer cut off
- HUD settings > Config has a test, "Gear B and C on the left": they are drawn left of the bar, as in the drawing. Whether
  the cluster draws there was not tried yet; untick it if nothing shows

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
