# What the first car's logs show

One car: a 2014 X5 30d (F15) with the original NBT, N57 diesel, ZF 8-speed automatic, xDrive, 6WA cluster and colour
HUD. The logs are from a development version before the first public release, except for the last section, which is from
release 0.5.3. No value here has been compared with ISTA.

- **Proven**: in the logs or a photo of this car, with only one explanation.
- **Likely**: fits the logs, but another explanation is possible.
- **Open**: not shown, or contradictory.

## Control units

From `22 F150`, the first three data bytes:

| Address | Unit | Index | Value file |
|---|---|---|---|
| 0x12 | engine, SGBD `D70BX7A0` | `0F1FA0` | `engine-dde7-bx7.cfg` |
| 0x18 | gearbox 8HP, SGBD `GSB231` | `0F14B0` | `gearbox-zf8hp.cfg` |
| 0x19 | transfer case | `0F1480` | none |
| 0x29 | stability control | `0F1BD0` | none |
| 0x1C | chassis management | `0F1650` | none |

An N57 can be a `D70BX7A0`, so the value file goes by the index, never by the engine's name.

## Proven on this car

| What | Evidence |
|---|---|
| The original NBT passes diagnostic requests through its MOST tunnel | 419 requests, 420 answers |
| It reaches the gearbox, transfer case, stability control and chassis management, not only the engine | `F150` answers from all five units |
| `22 F150`, `19 02 0C`, `22 F303` and a direct gearbox read work through it | answers in the logs |
| MOST server interface 4.4 | both apps attached |
| Several MOST clients at once | three ran together |
| Engine speed comes on MOST `05/00 CD0` by itself | 10 a second, 626 to 2120 rpm |
| Number, unit and bar show in the HUD | photo |
| The cluster accepts the HUD commands | 7349 sent, none refused |
| The startup guards and the draw guard | "proven" in both logs |

## Values

Engine values are two bytes, unsigned, big endian, read through `F303`. The answers are proven and the values plausible,
except where noted.

| Value | Unit | Identifier | Formula | Seen |
|---|---|---|---|---|
| Boost, absolute | 12 | 4841 | raw * 0.15259 hPa | 862 to 2165 hPa |
| Boost target | 12 | 42C8 | raw * 0.091554 hPa | 973 to 2311 hPa |
| Air pressure | 12 | 4CF0 | raw * 0.030518 hPa | 1019 hPa |
| Rail pressure | 12 | 4748 | raw * 0.0045777 MPa | 25.8 to 104.7 MPa |
| Rail target | 12 | 4715 | raw * 0.0045777 MPa | 27.0 to 110.2 MPa |
| Lambda | 12 | 4AF4 | raw * 0.001 | 1.177 to 32.767 (the top of the scale: very lean, or no value) |
| Charge air | 12 | 4843 | raw * 0.01 - 100 °C | 20 to 39 °C |
| Engine oil | 12 | 4517 | raw * 0.01 - 100 °C | 65 to 91 °C, **open**, see below |
| Gearbox oil | 18 | DA12, direct | raw - 48 °C | 50 to 86 °C |

42C8, 4715 and 4843 are not in the value file yet.

**Open:**

- iDrive's own oil temperature read 100 °C while the engine's sensor read 80 °C a few seconds later. Likely iDrive's value
  follows the cluster's gauge. NBT Dash shows the engine's sensor first.
- No log holds a reading of the DPF values (44BE, 44F8, 44BF, 44EF, 467E), torque (48A5) or the engine's copy of the
  gearbox oil temperature (4F7B).

### Answer times

| Read | Samples | Shortest | Average | Longest |
|---|---|---|---|---|
| Engine through `F303`, all three steps | 38 | 199 ms | 238 ms | 269 ms |
| Gearbox, direct | 5 | 46 ms | 59 ms | 75 ms |
| Transfer case, direct | 2 | 71 ms | 77 ms | 83 ms |
| Stability control, direct | 2 | 94 ms | 95 ms | 95 ms |

At best about four engine values a second.

The head unit sometimes answers NRC 21 (busy) or NRC 25 (no response from the unit). Both are normal: ask again later.

### Fault codes

`19 02 0C` to the engine unit gave 11 codes in 56 bytes, in 108 to 120 ms. The answer is `59 02 <mask>`, then four bytes a
code: three of code and one of status. Scanning again did not add codes.

## iDrive's own data (CDS)

```text
engine.temperature          {"temperature":{"engine":67,"oil":79}}
sensors.temperatureExterior {"temperatureExterior":4.0}
sensors.temperatureInterior {"temperatureInterior":19.3}
sensors.battery             {"battery":75}
sensors.fuel                {"fuel":{"range":62,"reserve":1,"tanklevel":5}}
driving.gear                {"gear":6}
driving.speedActual         {"speedActual":0}
driving.keyPosition         {"keyPosition":{"running":1,"starting":0,"accessory":1}}
```

Slow values repeat on their own rhythm: inside temperature about every 5 s, outside temperature and fuel every 5 or
10 s, battery about every 30 s (it can be `{"battery":255}`, not known: seen on 2026-12-30, after 75 and 76 on earlier days).

`driving.gear`: 1 is N, 2 is R, 3 is P, and 5 to 10 are the gears 1 to 6 (10 seen on 2026-12-30). That 11 and 12 are the
gears 7 and 8 follows from those and was not seen.

`driving.mode` is 3 at every start and 0 with the ignition off (nbt-aacp's plugin logs, 2026-12-28 and 30). It never
changed otherwise, so the numbers of Sport and ECO PRO on this car are open. 3 is taken for COMFORT, the mode this car
starts in; it was not compared with the car's display yet.

**D, S or M.** Not found. iDrive's list of car values (in its program `HmiMain3D`) has `driving.gear` and nothing for the
lever, and iDrive hands the gear on as the car sends it, one byte. No drive with the lever in S is noted, so it is open
whether another message on MOST changes with it. To find out: tick Navigation log and move the lever from D to S and back
a few times, some seconds each. Since 0.8.0 NBT HUD can ask the gearbox instead
([FINDINGS.md](FINDINGS.md#d-s-or-m)); this car's answer is open.

**The cluster.** At all six starts of 2026-12-17 that the eight saved log sets hold (several sets repeat a start), its function list was the same and
ended in `00 C0 70`, and it refused area 17 with error 9 after 3.22 to 3.23 s (nbt_cluster's logs): a 6WA-full.

## MOST and the HUD

- `05/00 CD0` is the engine speed: two bytes, big endian, a quarter rpm each (`0A 9E` = 679.5 rpm). 32 functions of this
  block were heard; the others are open.
- The cluster answers on `82/00`. Device ids are handed out at each start, so none may be stored.
- HUD fields (`kF15` in `apps/nbt-hud/hud.hpp`): container 01, distance 10, unit 0D, street 0C, bar 13, arrows 04 and 05.
  The drawing area is 207 by 152.

**Handover to CarPlay.** In this drive the route's arrows only came 20 s after the HUD rpm was switched off by hand.
Two causes, both proven:

1. NBT HUD watched only one of the two places a phone app writes its navigation state.
2. The phone app's cluster service (`nbt_cluster`) takes the bar's confirmations for iDrive's navigation, and waits 20 s
   after the last.

Both are changed in the code and not tried in the car yet: both places are watched, and the bar is sent without asking
for a confirmation.

## The shared reader lock

A reader keeps the lock for about 10 s after its page closes (proven). Switching between diagnostic apps therefore
fails at first, and works after 7 to 13 s. That is normal: retry, and do not report a fault.

## Release 0.5.3 on 2026-12-30: NBT HUD

One run of 35 minutes, parked at first and then driven. "Seen" is what the driver reported.

| What | Evidence |
|---|---|
| MOST server interface 4.3 | attached |
| 23985 commands sent, no send failed, no message lost | status and log |
| Gear A: the gear on the line above, the rpm whole below it | seen |
| Gear B and gear C show as intended | seen; both guards "proven" |
| Without confirmation the cluster refused the first shape; with confirmation all went on | log |
| `driving.gear` 5 to 10 are the gears 1 to 6. 11 and 12 did not come: the drive was not fast enough for gears 7 and 8 | log |
| `05/00` 228 carries the same gear number as `driving.gear` (one byte, 5 to 10 seen) | navigation log |
| Nobody else drew, so the handover to a phone's route is still open | `foreign=0` |

The bar itself is refused without confirmation as well (`227`, error 04, 2026-12-28, 221.491 s). Gear A was chosen 14 s
later and shown for 7 s in that state: text needs no such choice, but the bar beside it stood still then. Since 0.5.0 the
service changes over by itself.

**After a start.** nbt_hud starts 16 to 17 s after the head unit and then waited 20 s more. On 2026-12-27 the first drawing
came at 36.2 s; since 0.4.0 it listens 3 s longer (about 40 s). The first engine speed comes 45 ms after the page's
subscription (81.764 to 81.809 s on 2026-12-30), and the cluster confirmed the first commands within 0.25 s. Nothing in
the logs needs the 20 s; 0.5.5 waits 5 s.

`driving.gear` is told at changes only: subscribed at 81.764 s in P, the first value came at 114.197 s with the shift to D.
At two starts on 2026-12-28 a value did come 4 s after the subscription, with the head unit still starting.

**Area test**, parked, no route:

| Test | Areas | Size answered | Commands | Seen |
|---|---|---|---|---|
| 1 | 15, 16 | 286 x 150 | 26 confirmed | nothing |
| 2 | 0A, 0B | 0 x 0 | 22 confirmed | nothing |
| 3 | 08, 09 | 0 x 0 | 24 confirmed | two large 3s, on the right; three were sent, the third was likely cut off |
| 4 | 04, 05 | not asked | 12 shapes confirmed | one large 4, where test 3 stood; 5, 6 and 7, sent further left, not seen |

These are the four tests of release 0.5.3; later releases may draw something else under the same numbers.

**Photos of the HUD**, release 0.5.3, taken by hand through the windscreen. The positions are estimates, measured against
the known size of the drawn numbers and the dial:

| Photo | Seen |
|---|---|
| Gear A, 680 rpm | "D1", the rpm and the bar below one another, nothing overlaps |
| Gear C, 680 rpm | the whole dial with the gear in it, clear of "rpm" |
| Test 3 | two 3s and a part of the frame's top line; the left 3 touches "rpm" |
| Test 4, 1400 rpm | one 4 over the end of "rpm", its left stroke not seen; no 5, 6 or 7 |

- "rpm" reaches into the arrow's area (207 wide): to about x 20 with three digits, to about x 40 with four. The dial
  begins at x 48.
- Gear B was seen to work too; there is no photo of it.
- Not known: whether the HUD cuts off the left stroke of the 4 (x 10 to 22) or the camera missed it. Parts of BMW's own
  "km/h" and of the numbers are missing in the photos too.

A confirmation therefore says nothing about whether something is seen. What follows from it is in
[FINDINGS.md](FINDINGS.md#the-head-up-display).

**Navigation log**, 15 minutes: 162 functions, none left out, no speed limit found. See
[The map's speed limit](FINDINGS.md#the-maps-speed-limit).
