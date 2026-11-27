# SD-Card (SPI interface of the FPGA SoC)

The SPI interface of the Tang Nano FPGA SoC (`SPI_Interface.vhd`) is emulated with up to 2 SD cards
in SPI mode. The cards are used by the Grundprogramm (GP 7.10, `SDTEST`/`SDDISK`) and JADOS as hard disks
("Festplatte Typ: SDHC-Card").

## IO ports

| Port | Write | Read |
|---|---|---|
| 0x00 | CTRL: bit 7 enable, bits 6:4 chip select (`010` card 0, `100` card 1), bit 3 clock polarity, bits 2:0 clock divider | STATUS: bit 0 ready, bit 1 write collision |
| 0x01 | send a byte (starts the transfer) | received byte |

68000: 0xFFFE00 / 0xFFFE02, 68008: 0xFFFF00 / 0xFFFF01. A transfer is done at once, so the interface is always ready.

## SD card

The card is a SDHC card (CSD version 2, block addressing) with the size of the image file. Supported commands:
CMD0, CMD1, CMD8, CMD9 (CSD), CMD10 (CID), CMD12, CMD13, CMD16, CMD17/18 (read), CMD24/25 (write), CMD55, ACMD41, CMD58, CMD59.
The CRC is not checked. Writes go directly to the image file; a write protected file is a write protected card.

## Configuration

    - SDCard0: ./disks/sdcard.img
    - SDCard1:
    - KeyDILSwitches: 0x49

* The image is a raw dump of the card, its size should be a multiple of 512 KB (e.g. the 1 GB image
  `SW/Disks/sdcard_image_1GB_nkc_tang_nano_16_11_24.zip` of https://github.com/avg67/nkc).
* The GP uses the hardware SPI only if bit 6 of the DIL switches ("GDP-FPGA") is set. The FPGA SoC delivers 0x49.
* Booting: GP menu `N` (Booten), `7` (SD-Card).

## Shrinking a card image (tools/sdshrink.py)

JADOS uses only a small part of a card (e.g. 26 drives A..Z of 2.5 MB = 65 MB on a 1 GB card).
`tools/sdshrink.py` finds the JADOS drives by their track tables and cuts the image behind the last drive.
The size includes the extra 512 KB the GP needs (it calculates the card size as C_SIZE * 1024 blocks),
otherwise JADOS reports the last drive as invalid.

    python3 tools/sdshrink.py info sdcard_image_1GB_nkc_tang_nano_16_11_24.zip
    python3 tools/sdshrink.py shrink sdcard_image_1GB_nkc_tang_nano_16_11_24.zip resources/disks/sdcard_66MB.img --clean

* The input may be a raw image or a .zip/.gz/.xz archive.
* `--clean` fills the free tracks with zeros (they often contain old data of the card). The raw output is written
  as sparse file, so it needs only the space of the used tracks (66 MB image: 8 MB on disk, 2.7 MB as .xz).
* `--drives A-F` keeps only the drives A..F (JADOS reports the others as invalid). Drives with files are only
  dropped with `--force`.
* An output ending with .gz/.xz/.zip is written compressed (the emulator needs the raw image).
