<!-- SPDX-License-Identifier: GPL-3.0-only -->
# Wrapper page

The iDrive page framework both apps are built on: one page, up to 60 images (or none, with iDrive's own rows as NBT HUD), up to three toolbar buttons, a startup
guard and subscriptions to iDrive's car data (CDS). `apps/nbt-hud/page/` is the smaller example.

## An app's page

Build `page/entry.cpp` with this folder's `page.cpp`, `visit.cpp`, `subscriptions.cpp` and `tick.cpp`. It exports
`pluginAppInfo` with `wrapper_page::create<YourScreen>` and `wrapper_page::destroy`, and defines `wrapper_page::files`,
the app's install folder and RAM files (`files.hpp`). Each app has its own manifest, connector id, library, install
folder, `page/template.xml`, and text and image archives.

Keep state 10, focus event 20 and refresh action 21. A page with several toolbar buttons gives them actions 21, 22 and
23, and returns their number from `buttons()`; `pressed(i)` says which one.

## Screen

Derive a default-constructible class from `wrapper_page::Screen` (`screen.hpp`). The page owns one instance.

- `first()` and `count()` give a contiguous range of image models. Fill every slot of `ids` in model order.
- `blank(ids)` must reproduce the installed defaults before entry and on faults.
- Each 150 ms tick calls `expire(now_ms)`, then `select(data, ids)`. Check `data.valid` before using a reading. Only
  changed ids are sent to iDrive.
- `readings()` is a mask of `WRAPPER_RPM`, `WRAPPER_KMH`, `WRAPPER_NM`, `WRAPPER_COOLANT` and `WRAPPER_OIL` (default
  `WRAPPER_ALL`, zero for none).
- `speed(stamp_ms, kmh, valid)` gets individual speed samples. `timing() == true` is for timers only: it polls speed
  more often.
- `program()` names a short program in the app's folder that the page starts once per visit, after the first panel.

**Feeds.** `feed(i)` returns pointers to stable `Feed` entries, ending at null or after eight. For example,
`{"sensors.fuel", 700, 900, true}` asks for notifications every 700 ms, a GET after 900 ms of quiet, and logs the first
text.

- Subscriptions start at least 3 s after creation and stay registered. A GET that times out after 5 s pauses polling
  until a callback, a refresh or the next visit.
- Clear feed state in `enter()`. In `deliver(i, text, stamp_ms)`, store values with their time. The text lasts only for
  the call, and is null for incomplete or non-ASCII input (159 characters at most).
- `wrapper_page::cds::thousandths(text, "fuel", "range", value)` from `value.hpp` reads a number with up to six decimals;
  pass `"odometer", 0` for a scalar. A failure leaves the value unchanged.

## Layout

In `panel/layout.py`, `Panel.add` adds an installed PNG and `Panel.place` a model with its first image and position
inside 1024 by 374. `ImageSet<first, last>` and `copy` map the chosen ids to slots.

iDrive draws the first 60 images of a page and leaves out the rest, also when some are off screen.
`tools/build/idrive_page.py` checks that, a description under 100,000 bytes with at most 240 components and 240 models,
and the size of the image archive.

The split screen leaves the left 690 pixels. After `Panel.split = True`, `place` adds images for that layout only, and
`move` gives an image of the full layout its place there. An image without a place in a layout is hidden in it. iDrive
switches between both by itself.

## Startup

- The app loads only when `armed`. A USB kill file or `disabled` blocks it. A reload in the same boot, an unproven
  `attempt`, or an interrupted first display (`active` without `displayed`) disables it at the next load.
- The start is proven after 120 s (`proven`), the first display after 20 s of stable drawing (`displayed`). Leaving the
  page early clears the display attempt. Proofs belong to the installed library.
- During the first two minutes of an unproven app, `platform/idrive/notice.hpp` asks the driver to leave the head unit
  on. `tools/build/first_start_notice.py` adds that popup to each page and takes the ids 6 to 9 and 11 to 18.

`tests/test_page_host.cpp` and `tests/test_hud_page_host.cpp` run each app's page through its whole life on a PC.
