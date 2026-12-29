# Freezer monitor case

Two printed parts, 93.4 x 91.8 x 19.6 mm, for the 2.8 inch CYD (ESP32-2432S028R). Magnets hold it on a steel freezer door.
Not yet printed or tried on a real board.

## Parts

| Qty | Part | Use |
|---|---|---|
| 4 | Round magnet, 10 x 3 mm, neodymium | In the back, glued into the pockets from inside |
| 4 | M3 x 6 pan or button head screw | Board to front. They cut their own thread in 2.6 mm holes |
| 4 | M3 heat-set insert, 6.5 mm long, 4.2 mm plain end | Corner posts of the front |
| 4 | M3 x 8 countersunk screw | Back to front |
| 1 | Speaker, 8 ohm, up to 40 x 28 x 12 mm | Behind the grille, held with foam tape round its edge |

## Printing

The STL files are already the right way up: front face down, back flat. No supports. PLA is fine outside the freezer.

## Assembly

1. Press the inserts into the front. Fix the speaker behind the grille.
2. Plug in the speaker and the probe (CN1). Screw the board to the front.
3. Lay the probe cable in the notch in the bottom edge. Put a cable tie round it just inside the wall, so it cannot pull out. The notch is 5 mm wide.
4. Glue in the magnets, let the glue set, and screw on the back.

The screen reads the right way up with the speaker below it. If the picture is upside down, change `FLIP_SCREEN` in `src/config.h`.

The board model in the drawing is by Havenview (MIT licence), from the witnessmenow ESP32-Cheap-Yellow-Display project.
