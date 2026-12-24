# Firmware

CH32V307RCT6, built with ch32fun. `translator.c` is the hardware layer; the logic is in
`../core`.

```sh
make CH32FUN_ROOT=~/tools/ch32fun PATH=~/tools/xpack-riscv-none-elf-gcc/bin:$PATH -C ch32 build
make -C ch32 flash        # through a WCH-LinkE on the debug header
```

`board.h` is generated from `../hw/pinmap.json` by `gen_board.py`. The build stops if the
pin map moves a CAN or USB pin, or puts an analogue input on a pin with no ADC.

## How it works

- 8 MHz crystal, 96 MHz system clock, 48 MHz CAN clock. Bit timing is computed for any
  rate with a sample point near 80 %. A rate that cannot be made within 0.5 % leaves that
  bus off.
- Both CAN controllers receive by interrupt into one 256-frame queue, so frames are
  handled in the order they arrived across both buses.
- Each bus has a 64-frame transmit queue. The controller sends in queue order. If nothing
  has been sent for 50 ms (nobody acknowledging, bus fault), everything waiting on that
  bus is discarded and counted. Stale frames are never sent late.
- The transceiver S pins are high (listen-only) from reset and stay high until a checked
  configuration puts that bus in normal mode.
- Configuration lives in the last 64 KB of flash: a header, the compiled rules, and the
  rule text. It is CRC-checked and fully verified at every start.
- Independent watchdog, about 1 s.
- USB is a CDC serial port, product name "CAN Translator".
- Status LED: on = translating, slow blink = no configuration, fast blink = stored
  configuration refused. Bus LEDs flash on received frames.

## Not yet run on a chip: bring-up list

Work through these in order with a WCH-LinkE and a second CAN node.

1. Power from USB only. 3.3 V and 5 V rails correct. Current sane.
2. Flash. Status LED blinks slowly (no configuration).
3. USB enumerates as "CAN Translator". `cantr status` answers.
4. **Clock.** Scope a transmitted frame: one bit at 500 kbit/s is 2.00 us. This proves
   the crystal, the PLL setting and the 48 MHz CAN clock assumption (`pclk1()`).
5. **Fail-silent.** With no configuration, both S pins are high and the module does not
   acknowledge frames on either bus.
6. Upload a two-line bridge file. Frames pass both ways. `cantr status` counts them.
7. **Interrupt numbers.** ch32fun's header has no CAN2 interrupt numbers; they are
   defined in `translator.c` as 79, 80 and 82 from the vector table. If bus B receives
   nothing while bus A works, look here first.
8. **Shared filters.** CAN2's filters live in CAN1's registers (bank 14 up). If bus B
   receives nothing, check `can_init()`.
9. Flash store: upload, power-cycle, the configuration is still running. The store
   address (0x08030000) assumes it is inside the chip's flash for whichever
   flash/RAM split the option bytes select; it is for every split the datasheet lists.
10. Load test: a busy 500 kbit/s bus both ways for an hour. `cantr status` must show no
    lost frames.
11. Unplug bus B while translating. Within 50 ms the queue is flushed and counted; on
    reconnecting, traffic resumes with no burst of old frames.
12. Inputs and supply reading against a meter. Outputs switch a load.
13. Hold BOOT while plugging USB: does the factory bootloader appear on this port
    (`wchisp info`)? If yes, firmware can be updated without the debug probe.
14. Watchdog: halt the core with the debugger; the module resets and comes back
    translating.
15. USB through the main connector: unplug the USB-C cable, power the module from VIN,
    and connect a USB lead to J1 pins 6 (D+), 7 (D-) and 12 (ground). It enumerates and
    `cantr status` answers. Never connect both USB routes at once.

## Known gaps

- The USB IDs (1209:d035) are ch32fun's test pair. A product needs its own.
- No firmware update over the normal USB protocol. Use the bootloader or the probe.
- Bus error counting is coarse: state changes only, not every error frame.
