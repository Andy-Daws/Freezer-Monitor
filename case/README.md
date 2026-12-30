# Freezer monitor case

> **Do not use `Freezer Monitor Case-Res.sc` at present.** It is an unchecked copy of the `-Cap` drawing, meant for the resistive touch display. The USB opening, screen height and other fits have not been checked against that display.

Files ending in `-Cap` are for the capacitive touch display.

Two printed parts, 100 x 75 x 20 mm, for the 2.8 inch CYD (ESP32-2432S028R). Magnets hold it on a steel freezer door.
Not yet printed or tried on a real board.

## Parts

| Qty | Part | Use |
|---|---|---|
| 7 | Round magnet, 10 x 3 mm, neodymium | 4 in the back and 3 in the bottom edge of the front, glued into the pockets from inside |
| 4 | M3 x 6 pan or button head screw | Board to front. They cut their own thread in 2.6 mm holes |
| 4 | M3 heat-set insert, 6.5 mm long, 4.2 mm plain end | Corner posts of the front |
| 4 | M3 x 8 countersunk screw | Back to front |
| 1 | Speaker, 15 x 10 x 3.5 mm, 80 mm leads, 1.25 mm 2-pin JST plug | Inside the front, centred below the screen, stuck over the slots with its own sticky ring |

## Printing

The STL files are already the right way up: front face down, back flat. No supports. PLA is fine outside the freezer.

## Assembly

1. Press the inserts into the front. Glue the 3 bottom-edge magnets into the front and let the glue set.
2. Plug the speaker into the board, then screw the board to the front. Plug in the probe (CN1).
   Stick the speaker to the inside of the front, below the screen, with its sticky ring round the slots.
3. Lay the probe cable in the round groove in the right side, below the USB opening. The back cover clamps it: the hole closes to 3.3 mm, to grip a 3.8 mm cable by 0.5 mm.
4. Glue the 4 magnets into the back, let the glue set, and screw on the back.

The screen reads the right way up with the wider border below it. If the picture is upside down, change `FLIP_SCREEN` in `src/config.h`.

The board model in the drawing is by Havenview (MIT licence), from the witnessmenow ESP32-Cheap-Yellow-Display project.
