# Classic Tetris board layout — reference facts from screenshots

Sources: LaunchBox Games Database screenshot (400x250) and Dead Park
article renders (480x432), fetched 2026-12-25. Images in docs/refs/.

Confirmed layout (top to bottom):

1. Playfield on the LEFT, 10 cells wide, enclosed by a decorative
   "brick wall" border (checker/brick texture column on each side;
   top edge bordered too).
2. Right column, top to bottom:
   - SCORE: label in a rounded banner box, value in a SEPARATE rounded
     box below it.
   - LEVEL: label + value inside ONE rounded box.
   - LINES: label + value inside ONE rounded box.
   - NEXT preview: large rounded square box at the BOTTOM of the column,
     piece drawn inside it.
3. Right column background is solid dark (in the color photo it is the
   dark green field); boxes are light with dark outlines.
4. Line-clear flash state visible in renders: completed rows shown in
   alternating shades before they vanish.

Terminal adaptation decisions (project): 2 terminal columns per game
cell; solid U+2588 cells preferred by user over outlined cells; brick
border may be approximated with a box-drawing/shaded bezel; monochrome
classic 4-shade look approximated with 256-color palette + basic fallback.
