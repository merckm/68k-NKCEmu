# GDP replay tests

Replays the bus stimulus of the GDP936X VHDL testbench (`reference_images/gdp_tb.vhd`)
against the emulator's GDP64 model without CPU and compares the displayed page
with the testbench dump (512x512, each GDP line doubled).

Generate a stimulus file (up to the N-th `do_dump <= true;`):

    tools/tb2stim.py reference_images/gdp_tb.vhd -d 1 -o tests/gdp/gdp_tb_dump1.stim

Build and run:

    cmake -DNKC_BUILD_TESTS=ON .. && make gdp_replay && ctest

Add `-DNKC_GDP_COLOR=ON` for the GDP color extension build (defines `GDP_COLOR`,
removes COL256; the `Col256*` config keys are still parsed but unused).

Manual run (diff image: green = only in reference, red = only in emulator,
yellow = different color with `-m rgb`):

    ./gdp_replay -r ../reference_images/gdp_page0.png -o emu.png -d diff.png ../tests/gdp/gdp_tb_dump1.stim

Note: `reference_images/gdp_page0.png` is the FPGA testbench dump, corrected in the
columns x = 5 and 11 of the bottom text line (32 pixels): the gap column between symbols
drawn with background (CTRL2 bit 5) is written with the background color since the fix of
gdp_character.vhd (whole advance width: 6 columns, 4x4 block 4); the original dump had the
old behaviour (5 columns).

Tests:
- `gdp_tb_dump1`: lit/unlit mask against the FPGA reference (`NKC_GDP_TB_DUMP1_MAXDIFF`
  in CMakeLists.txt): the color build matches exactly (0), the mono build differs only
  in pixels caused by colors (background colors, color XOR).
- `gdp_tb_dump1_clut` (color build only): color index compare against the FPGA
  reference (`-m clut`: both images are mapped to the nearest of the 16 default CLUT
  colors, because the testbench dump uses other RGB levels); limit
  `NKC_GDP_TB_DUMP1_CLUT_MAXDIFF`.
- `gdp_tb_dump1_mono_regression` (mono build only): exact match with the frozen emulator output
  `gdp_tb_dump1_mono.png` (guards refactorings of the framebuffer).
- `gdp_page_test`: unit test for write/display page (0x60), clear on the write page,
  hardscroll (0x61, bit 0 ignored, wrap at 256 lines) and clipping at y >= 256.
- `gdp_char_test`: symbol rasterizer like gdp_character.vhd: pen advance (also with pen
  up / rotated), 4x4 block (font symbol 0x81), tilted symbols with y scaling and
  (color build) the character background of CTRL2 bit 5 (whole advance width incl. the gap
  column), the user font and smoothed symbols (GDP reg 15 bit 1).
