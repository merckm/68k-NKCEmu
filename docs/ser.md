# SER (6551 serial interface)

The 6551 of the SER card / the Tang Nano FPGA SoC (`Ser1.vhd`) at the IO ports 0xF0..0xF3
(data, status / soft reset, command, control).

## Host connection

The serial line is emulated with UDP on localhost: the emulator receives on port **60001** and sends
to **127.0.0.1:60002**. The socket is opened when the control register is written with the receiver
clock bit and a baud rate (e.g. 0x1E). With `socat` a pseudo terminal (no root rights needed) or a real
serial port can be connected:

    socat -d -d pty,raw,echo=0,link=$HOME/ttyNKC UDP-DATAGRAM:127.0.0.1:60001,bind=127.0.0.1:60002
    picocom $HOME/ttyNKC

    socat /dev/ttyUSB0,raw,echo=0,b9600 UDP-DATAGRAM:127.0.0.1:60001,bind=127.0.0.1:60002

## Interrupt

Like in the SoC the 6551 interrupt shares the level 5 interrupt (autovector) with the FPGA timer.
It is active as long as

* a received byte is available and command bit 1 = 0 (cleared by reading the data register), or
* the transmitter took a byte and the command bits 4:2 = 001 (cleared by writing the data register or by
  another transmitter control). The emulation sends at once, so this interrupt comes directly after
  writing a byte.

Status bit 7 shows the interrupt; reading the status does not clear it (like the SoC, unlike a real 6551).
After a reset the command register is 0x02 (receiver interrupt disabled). The soft reset (write to the
status port) clears the control bits 4:0 and the receiver, the command register is not changed.
