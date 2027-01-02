# Supported engines and gearboxes

The app is for F-series cars with the **original NBT** head unit (roughly 2012 to 2016; NBT Evo is not supported).
When the page opens, the reader asks the engine unit (0x12) and the gearbox unit (0x18) which BMW description file
(SGBD) they are, with `22 F150`, and loads the matching value files from [`profiles/`](../profiles). A car the
catalogue does not know gets the generic files. `car.cfg` can force a file if detection picks the wrong one.

Everyone gets, on every engine: coolant, engine oil, battery, outside and cabin temperature and range
from iDrive's own car data (CDS), and the fault codes of the engine and gearbox units.

**How sure:** *car* = read on a car and compared with ISTA or Tool32; *shown* = read on a car, not compared;
*code* = in another project's code for that engine, not known to have been read; *SGBD* = only in BMW's description
tables as other projects read them; *guess* = taken from a sibling engine, shown on screen with a question mark.
Each value line in `profiles/` carries this as its last word. "Models" comes from general knowledge and is not checked: detection goes by
the unit, not the model.

## Engines

| Engine | Models (not checked) | Units (SGBD) | File | Extra values | How sure |
|---|---|---|---|---|---|
| N57 diesel | F01/F02 730d/740d, F07 530d GT, F10/F11 530d/535d, F12/F13 640d, **F15/F16 30d/40d**, F25/F26 30d/35d, F30/F31/F34 330d/335d, F32/F36 430d/435d | D73N57A0, D73N57E0 | `engine-dde7-n57.cfg` | boost, rail pressure, intake air (4846), gearbox oil (engine's copy); **DPF**: soot, pressure, km since regeneration, exhaust temperature, regeneration (the engine's operating mode 467E); the standard OBD-II PIDs as second source for pressure, exhaust temperature and regeneration; engine oil from the engine's own sensor (4517) | oil sensor: car (F11 530d). Boost, DPF, regeneration and the rest: SGBD. OBD DPF PIDs: SAE standard, not seen on a BMW. The F303 way of reading these DDEs: shown on an F11 530d and an F32 435d |
| N47 diesel | F10 520d/525d, F20/F21 116d to 125d, F25 18d/20d, F30/F31 316d to 325d, F15 25d (to 2015) | D72N47A0 | `engine-dde7-n47.cfg` | **DPF**: soot and pressure, km since regeneration, exhaust temperature, regeneration (467E, OBD as second source); boost, intake air, gearbox oil, engine oil sensor | soot and DPF pressure: car (F10 520d through NBT); km and exhaust: shown; boost, regeneration, oil sensor: SGBD |
| B37/B47/B57 and late N47/N57 diesel | F20/F30 LCI and others from 2015 (many with NBT Evo) | D70BX7A0, D75BX7A0, D83BX7C0 | `engine-dde7-bx7.cfg` | boost, torque, rail pressure, gearbox oil, engine oil sensor, battery charge when iDrive gives none; **DPF**: soot, pressure, km since regeneration, exhaust temperature, regeneration (same identifiers as the N57; OBD-II as second source) | boost, torque, lambda: shown (F32 435d, over Ethernet); boost, lambda, rail pressure also on the F15 30d; rest SGBD |
| N55 petrol | F01 740i, F10 535i, F12 640i, F15 35i, F20 M135i, F25 35i, F30 335i | MEVD172, MEVD172Y, N55_ALP | `engine-mevd172.cfg` | boost, rail pressure, intake air, oil pressure | boost: code; rest SGBD |
| N20/N26 petrol and others on MEVD17.2.4/.5 | F10 520i/528i, F20 120i/125i, F25 20i/28i, F30 320i/328i | MEVD1724, MEVD1725 | `engine-mevd1724.cfg` | boost (4205/4201, OBD if refused), rail pressure, intake air, oil pressure | SGBD; OBD through the tunnel not tried |
| V8 N63TU / S63TU | F01 750i, F10 550i and M5, F12/F13 650i and M6, F15 50i, F85/F86 X5 M / X6 M | N63TU_R0, S63TU_R0, MSD87_R0, second bank at 0x13 | `engine-v8-twin.cfg` | intake air, oil pressure; faults of both banks | SGBD |
| S55 | F80 M3, F82/F83 M4 | S55 | `engine-s55.cfg` | intake air, oil pressure | SGBD |
| Others on MSD87 / MSV90 | N54 and others | MSD87, MSV90 | `engine-msd87.cfg` | boost, intake air (4200) | SGBD |
| B38/B48/B58 DME_BX8 / DME8FF_R, S63 MSS08 and other late units | mostly later F-series and G-series | named in `index.cfg` | `engine-generic.cfg` | boost and intake air from OBD-II | OBD through the tunnel not tried |
| Anything else, or an engine unit that does not answer `22 F150` | | MSD85 and unknown | `engine-generic.cfg` | boost and intake air from standard OBD-II PIDs | OBD through the tunnel not tried |

## Gearboxes

| Gearbox | Units (SGBD) | File | Values | How sure |
|---|---|---|---|---|
| ZF 8-speed automatic (nearly every automatic F-series) | GSB231, GKEB23TU (named for the F15 in BMW's table), GKEHY23, GKEG3HY, GSZFB1, GSZFBHY1, GSZFBCE | `gearbox-zf8hp.cfg` | gearbox oil (the gear is not read) | car with Tool32 (F10) and over Ethernet (GKEB23TU); through the original NBT's tunnel on the F15 (GSB231) |
| M dual-clutch, F10 M5 / F12 M6 | DKG_10 | `gearbox-dkg.cfg` | gearbox oil | SGBD |
| Others (M3/M4 DCT, 6-speed GS100A, unknown) | | `gearbox-generic.cfg` | fault codes only | |
| Manual | no unit | `gearbox-generic.cfg` | shows "no answer" | |

**The lever (D, S, M)** is read by NBT HUD only, when ticked there: `22 DA27` and `22 4423` of an 8-speed (*code*: NBTFoundry, for an
F36).

## Head-up displays (NBT HUD)

| Cluster | Cars it was seen in | How sure |
|---|---|---|
| 6WA-full | F10, F11, F15, F25 | car: NBT HUD 0.5.3 on an F15 |
| 6WA-extended with a HUD | F30, F31, F34, F36, F82 | code: fields from nbt-aacp, which shows arrows there |
| 6WB with a HUD | F07, F10, F11 | car: NBT HUD 0.8.0, parked ([logs](CAR-LOGS-6WB.md)) |
| the F15 made for China | one | code: field numbers from its owner |

NBT HUD finds out by itself which one it is; see [its README](../apps/nbt-hud/README.md#which-cluster).

## Through the original NBT

On an F15 30d ([CAR-LOGS-F15-30D.md](CAR-LOGS-F15-30D.md)) the head unit passed requests to the engine and the gearbox
unit: identity (`22 F150`), fault codes (`19 02`, engine) and the gearbox oil temperature came back.

Still open: standard OBD-II (`01`) through this tunnel. A refusal or silence does not stop the reader.
