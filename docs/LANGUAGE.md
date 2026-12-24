# The rule language

A rule file is plain text. `cantr check file.ctr` compiles it and reports mistakes with a
line number. `cantr sim file.ctr log` runs a recorded log through it on the PC.
`cantr upload file.ctr` sends it to the module.

`#` starts a comment. Numbers are decimal, `0x` hex or `0b` binary. All values are 32-bit
signed integers. There are no fractions: write `x * 39 / 10`, not `x * 3.9`.

## Set-up lines

```
bus a 500000            # bit rate of bus a
bus b 125000 listen     # bus b: receive only, never transmit
pass a>b                # frames from a that no rule matches go to b (this is the default)
drop b>a                # frames from b that no rule matches are not forwarded
var rpm                 # a variable, starts at 0
var gear = 3            # a variable with a starting value
```

A bus with no `bus` line is switched off. The two buses may run at different bit rates.
Up to 64 variables. They keep their values between frames and are shared by all rules.

## Receive rules

```
on a 0x280              # a frame with ID 0x280 arrives on bus a
    ...statements...

on b 0x18FEF100 ext     # 29-bit ID
on a 0x100 mask 0x7F0   # IDs 0x100 to 0x10F
on a 0x280 as engine    # give the rule a name, for age()
```

When a frame arrives, the first rule that matches it runs. The statements work on a copy
of the frame. When the rule ends, the copy is sent on the other bus. `drop` stops the
rule and sends nothing. A rule with no statements passes the frame unchanged.

A frame that matches no rule follows the `pass` / `drop` line for its direction.

## Timed messages

```
every 10 ms send b 0x0C9                       # 8 bytes, all zero to start with
every 100 ms send a 0x3D0 dlc 4 data 01 00 FF  # start from these bytes (hex)
every 20 ms send b 0x18FF0001 ext as keepalive
    ...statements...
```

Each time the period comes round, the statements run on a fresh copy of the starting
frame and the result is sent. `skip` stops the rule and sends nothing this time.

## Statements

```
d[3] = value            # set data byte 3 (0 to 7)
le(16, 12) = value      # set a signal: 12 bits, low bit at bit 16, low byte first (Intel)
be(7, 16) = value       # set a signal: 16 bits, high bit at bit 7, high byte first (Motorola)
id = value              # change the ID
dlc = value             # change the length (0 to 8)
ext = 1                 # make it a 29-bit frame (0 for 11-bit)
rpm = value             # set a variable
out1 = value            # switch output 1 on (non-zero) or off (zero); also out2
drop                    # send nothing (skip means the same)

if value
    ...
else
    ...
end
```

## Values

```
d[3]                    # data byte 3
le(16, 12)   be(7, 16)  # unsigned signal
sle(16, 12)  sbe(7, 16) # signed signal (two's complement)
id   dlc   ext          # of the frame being handled
rpm                     # a variable
in1   in2               # the two inputs, in millivolts at the connector pin
vin                     # supply voltage in millivolts
ms                      # milliseconds since the module started
age(engine)             # milliseconds since the rule named "engine" last ran
min(a, b)  max(a, b)  abs(a)
xorsum(0, 6)            # XOR of data bytes 0 to 6
sum(0, 6)               # sum of data bytes 0 to 6
crc8(0, 6, 0x1D, 0xFF, 0xFF)   # CRC-8 of bytes 0 to 6: polynomial, start value, final XOR
map(gear, 0: 0x50, 7: 0x52, 8: 0x4E, 0x44)   # look-up; the last value is used when nothing matches
```

Operators, as in C, strongest first: `- ~ !` (one value), `* / %`, `+ -`, `<< >>`,
`< <= > >=`, `== !=`, `&`, `^`, `|`, `&&`, `||`. Use brackets when in doubt. Division by
zero gives 0. A comparison gives 1 or 0.

`age()` of a rule that has never run is a very large number, so `if age(engine) > 200`
is also true before the first engine message arrives.

## Bit numbering

Bits are numbered as in a DBC file, so start bits and lengths can be copied from one:
bit 0 is the lowest bit of byte 0, bit 7 its highest, bit 8 the lowest bit of byte 1.

- `le(start, length)`: `start` is the signal's lowest bit. The signal grows upwards.
- `be(start, length)`: `start` is the signal's highest bit. A 16-bit value held in bytes 1
  and 2, high byte first, is `be(15, 16)`.

## Things to know

- Only the first matching rule runs for a frame. Put the specific rule before a `mask`
  rule that would also match.
- A rule cannot loop, and it cannot send more than one frame. To send a second frame
  from received data, store what you need in variables and build it with `every`.
- A counter is a variable: `count = (count + 1) & 15`, then `le(48, 4) = count`.
- Set the checksum last, after every other byte is final.
- Bytes beyond `dlc` are sent as zero.
- Limits: 96 rules, 64 variables, 16 KB compiled. `cantr check` reports the size.
- Frames with the remote-request bit set are matched and forwarded like any other.
