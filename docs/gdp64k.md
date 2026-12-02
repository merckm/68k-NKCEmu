# GDP64K Graphics Card

![GDP64K-Graphics card](./GDP64K.png)

## Features

1. The GDP window of 512*256 pixel can be scalled to better fit modern high resolution displays and make the viewport more quadratic resembling an original monitor.
2. While the GDP Window is active, the following 4 function keys are acitve:

- F1: Toggle to full screen more (Only the GDP64 window will be displayed in full screen mode)
- F2: Rewind the cassette tape
- F3: Reset the computer (Same as pressing the Reset-button on the front panel)
- F4: Toggle trace mode (Instruction trace is displayed on the console, only usefull for debuging)

## Configuration

The following section of the configuration file is used to configure the printer file:

    - GDP64XMag: 2              # Magnification factor for the GDP64 display in X direction      
    - GDP64YMag: 3              # Magnification factor for the GDP64 display in Y direction

## FPGA extensions (color build)

The color build (`NKC_GDP_COLOR=ON`) emulates the extensions of the GDP936X in the Tang Nano FPGA:

* 16 colors with CLUT (ports 0xA0..0xA7), CTRL2 bit 5: symbols with background color (the whole
  advance width incl. the gap column to the next symbol: 6 columns, 4x4 block 4)
* user character set: CTRL2 bit 4 selects it, register 14 (0x7E) writes it at X (bits 8..0), X is incremented
* register 15 (0x7F) bit 1: smoothed symbols. Scaled characters get rounded corners: an empty glyph
  pixel gets a corner where the two neighbours are set and the diagonal neighbour is empty (like the
  character rounding of the SAA5050). Filled are the sub-pixels in the triangle u + v < 1 of the corner,
  at scale 2 this is Scale2x. Smoothing is only active if both scales are >= 2 (with 2x1 the centre
  of M / W would be filled). The raster symbol 0x7F (checkerboard)
  is never smoothed. Register 15 is readable: bits 1..0 (smoothing, 256 colors), bits 7..2 read 0.
* register 15 (0x7F) bit 0: 256 color mode like the FPGA (gdp_kernel.vhd / gdp_video.vhd): 512x512 pixel,
  one byte per pixel is the CLUT index (16 color mode: upper nibble), foreground / background colors
  0xA0 / 0xA1 are 8 bit. Drawing, clipping and clear screen use 512 lines, the hardscroll
  ((value & 0xFE) lines) wraps at 512 lines. The 512 lines are shown in the same window height.
  Tests: COLOR2, COLOR3, APFEL256 on drive C: of the SD card image (APFEL256/257 call GP routines
  at absolute addresses of another GP build and crash with the GP710R5 ROM).

## Limitations

1. Drawing speed is not simulated and will depend on the host CPU speed.
2. Only software rendering is used to avoid peoblems when running in virtual machines like Virtual Box.

## Future Enhancements

1. (Maybe) Addition of a GDP64HS mode.

## References

1. Description on NDR-NKC.de (https://www.ndr-nkc.de/compo/graf/gdp64k.htm)
