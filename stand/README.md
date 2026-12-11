# A stand for the display

![The display in the stand](../docs/stand-dashboard.jpg)

*A computer rendering of the model, not a photograph. The screen shows demo data only: everything on it is made up.*

![The stand on its own](../docs/stand-bare.jpg)

A light, open-frame desk stand for the Guition JC8012P4A1C, designed for this project. It holds
the display in landscape, leaning back at 57 degrees from the desk, which faces a seated person
squarely at a normal desk distance. There are no screws: the display rests in the stand by its own
weight.

| | |
|---|---|
| ![Front](stand_with_screen_front.png) | ![Back](stand_with_screen_back.png) |
| ![Side](side_view.png) | ![The ledge at the bottom edge](ledge_detail.png) |

**The stand has not been test-printed yet.** The design was checked on the computer against the
display's published dimensions, and the settings below are what it was designed for. If you print
it, a note on how it went is welcome as an issue.

## Files

| File | For |
|---|---|
| `screen_stand.3mf` | most slicers (OrcaSlicer, Bambu Studio, PrusaSlicer, Cura) |
| `screen_stand.stl` | any slicer |
| `screen_stand.step` | changing the design in a CAD program |
| `screen_stand_drawing.pdf` | the technical drawing: three views, main dimensions, tolerances and notes (A3, 1:2) |

One part, 230 x 165 x 139 mm, 133 cm³ of plastic if printed solid.

## Drawing

[![Technical drawing of the stand](screen_stand_drawing.png)](screen_stand_drawing.pdf)

The sheet as a PDF: [screen_stand_drawing.pdf](screen_stand_drawing.pdf). It gives the overall size
(230 x 165 x 139.4 mm), the 57 degree tilt, the pocket pattern for the display's four bosses
(212.8 x 128.7 mm) and the general tolerances for a printed part.

## Print settings

| Setting | Value | Why |
|---|---|---|
| Orientation | as it comes in the file: feet flat on the bed | it was modelled in this position |
| Supports | none | the only overhangs are the arched tops of four 7.8 mm pockets, which bridge by themselves |
| Bed | at least 235 x 170 mm, 140 mm high | the part's footprint is 230 x 165 mm |
| Nozzle | 0.4 mm | the ledge lips are 1.7 mm thick and the pockets have 0.15 mm of play |
| Layer height | 0.2 mm | |
| Walls | 3 | the frame's bars are thin, so they print almost solid |
| Top and bottom layers | 4 | |
| Infill | 15 to 20 %, gyroid or grid | only the feet and the two side frames have room for infill |
| Material | PLA; PETG if the display stands in the sun or a warm room | the display weighs 550 g, so strength is not the limit |
| Brim | 5 mm, if your long prints tend to lift at the ends | the floor bars are 230 mm long and thin |
| Bed adhesion | a clean plate | the part touches the bed only with its feet and two bars |

Expect roughly 100 g of filament with these settings; 165 g would be the part printed solid. Both
are estimates from the model's volume, not weighed prints.

## Fitting the display

The display has four round bosses near the corners of its back. The stand has a pocket for each.

1. Stand the display's bottom edge behind the two small lips at the front of the stand.
2. Lay its top back until the upper bosses drop into their pockets.

The pocket at the bottom of one side is round and sets the position. The other three are slightly
long, so that normal print shrinkage cannot make them bind. If the display does not seat, check the
pockets for strings or a rough first bridge layer and clean them with a 7.5 mm drill bit turned by
hand.

## The cable

Each side rail is an open channel, with a slot down through the frame and a groove under the rear
foot, so the USB-C cable can leave behind the stand out of sight. Both sides have it; use the one
your display's port is on. A USB-C cable with a right-angle plug fits best: there are 28 mm between
the display's back box and the frame.

## Changing it

`screen_stand.step` opens in any CAD program. The tilt is the dimension most worth changing: 57
degrees suits eyes about 47 cm above the desk and 60 cm away. Sitting lower or further back wants
it steeper (about 61 degrees), sitting higher or closer wants it flatter (about 52 to 54 degrees).

It is covered by the same licence as the rest of the project (see `LICENSE` in the main folder).
