# What the logs of the first car with a 6WB show

One car with the original NBT, a 6WB cluster and a head-up display; its model is not noted. NBT HUD 0.8.0, layout Large, logs saved
on 2027-01-02. They cover one start, 184 s, parked in P with the engine idling. "Seen" is what the driver reported; there is no photo.

## Proven

| What | Evidence |
|---|---|
| The function list ends in a range from C01 (`1C 01 C0 A0`) | log |
| Area 17 is 309 x 330 on 82/00 and 292 x 185 on 82/02, the HUD's own terminal: recognised as a 6WB with a HUD | log |
| The HUD's areas 1F and 20 are both 176 x 116, the size the code took from an F10 | log |
| The recognition took 1.6 s on transmission type 0, from the first question to the last answer | log |
| State word C01 = `7C79` with the HUD on | log |
| The bar (`227`) is refused without confirmation: error 04, as on the F15 | log |
| With confirmation nothing was refused in the 150 s after it, and no gap of 5 s in the answers | log |
| The HUD shows the drawing | seen |
| The rpm and the large gear had been drawn for 2 minutes at an earlier start | `draw-proven`, `gear-proven` |
| The engine speed comes 10 times a second on `05/00` CD0, 20606 messages and none lost | log |
| The current gear is answered 0.6 s after it was asked for, the driving mode after 9 s: P shows without a shift | page log |
| MOST server interface 4.3 | attached |

## What went wrong, changed in 0.8.2

- **The gear stayed at P** (seen). The page's one question for the gear took the place of its subscription, and its handler took no
  second value ([FINDINGS.md](FINDINGS.md), "After the car's start"). The driving mode had the same fault.
- **The fields were hidden and shown again 40 ms after the first drawing.** It began by the type of the last start, before the last
  answer about area 20. Nothing stood in that area yet.
- **The one refused bar** was sent by that hiding, before the form with confirmation had been chosen.

## Open

- The gears 1 to 8, R and N, and the change from one drawn gear to the next (from area 1F to 20 and back)
- The bar and the rpm while driving, a route of BMW's navigation or of a phone
- Text, Dial and Sport, and D, S or M
- Whether everything is whole and clear of BMW's texts: needs a photo
