# ALU checks

## Test on the board

Use the phone at [http://192.168.4.1/](http://192.168.4.1/) after connecting to the ShrikeFi Wi-Fi. Compare the LCD with these expected values. The flags follow the screen order.

| Operation | A | B | Y | Decimal | C | Br | Z | N | V |
|---|---|---|---|---|---|---|---|---|---|
| ADD | 15 | 1 | 0000 | 0 | 1 | 0 | 1 | 0 | 0 |
| ADD | 7 | 1 | 1000 | 8 | 0 | 0 | 0 | 1 | 1 |
| SUB | 3 | 5 | 1110 | 14 | 0 | 1 | 0 | 1 | 0 |
| SUB | 8 | 1 | 0111 | 7 | 1 | 0 | 0 | 0 | 1 |
| AND | 10 | 6 | 0010 | 2 | 0 | 0 | 0 | 0 | 0 |
| OR | 10 | 6 | 1110 | 14 | 0 | 0 | 0 | 1 | 0 |
| XOR | 10 | 6 | 1100 | 12 | 0 | 0 | 0 | 1 | 0 |
| NOT A | 5 | — | 1010 | 10 | 0 | 0 | 0 | 1 | 0 |
| SHL A | 9 | — | 0010 | 2 | 1 | 0 | 0 | 0 | 0 |
| SHR A | 3 | — | 0001 | 1 | 1 | 0 | 0 | 0 | 0 |

For SUB with 3 and 5, the four result bits are 1110. This is 14 unsigned and −2 signed. To interpret a result with bit 3 set as a signed value, subtract 16 from its unsigned value.

To test invalid entry, type 16 into A and press Send. The ESP32 should show INPUT ERROR and skip the SPI transaction. Enter 15 to recover.

## Run the Verilog simulation

Run these commands from the extracted project directory with Icarus Verilog installed. The default test speeds up the SPI clock for the exhaustive sweep. The initial smoke checks run at 100 kHz.

```sh
iverilog -g2012 -s tb_alu_spi -o alu.vvp fpga/main.v tests/tb_alu_spi.v
vvp alu.vvp
```

To run all 2,048 cases at 100 kHz, add the following command. The optional vectors file lists opcode, A, B and all seven received bytes.

```sh
vvp alu.vvp +nominal +vectors
```

With Yosys installed, these optional commands synthesize a generic 5-input LUT netlist and retest it. Run the commands from the same folder.

```sh
yosys -p "read_verilog fpga/main.v; synth -top top -flatten -lut 5; check -assert; write_verilog -noattr netlist.v"
iverilog -g2012 -s tb_alu_spi -o netlist.vvp netlist.v tests/tb_alu_spi.v
vvp netlist.vvp
```

## SPI contract

Use mode 0, MSB first and a 100 kHz application clock. CS stays low for all seven bytes. The MCU allows at least 5 µs from selecting to clocking and holds CS high between frames. The FPGA samples MOSI on rising edges and updates MISO after falling edges. CS high resets the frame counter, including after a partial transaction.

| Byte | MOSI from ESP32 | MISO from FPGA |
|---|---|---|
| 1 | 0xA0 OR opcode | Ignore |
| 2 | A in bits 7–4, B in bits 3–0 | Ignore |
| 3 | 0x00 | 0x58 OR opcode |
| 4 | 0x00 | Echo of byte 2 |
| 5 | 0x00 | Inverted Y in bits 7–4, Y in bits 3–0 |
| 6 | 0x00 | Bits 7–5 are 110. Bits 4–0 are C, Br, Z, N and V |
| 7 | 0x00 | Inverted byte 6 |

For 15 + 1 the expected MOSI bytes are `A0 F1 00 00 00 00 00`. The returned bytes after the first two are `58 F1 F0 D4 2B`. Echo and complement checks catch single-bit errors in the reply. Some multiple-bit errors can pass.

## What was verified

- Icarus Verilog 12.0 passed all 2,048 combinations at the nominal SPI speed and in the accelerated test. It also checked invalid headers, interrupted commands and replies, and output enable.
- Yosys 0.52 reported no errors in its generic synthesis check. The synthesized netlist passed the accelerated test.
- Arduino CLI compiled the ESP32-S3 sketch with Espressif core 3.3.10 and hd44780 1.3.2, both without an image and with a synthetic byte array for testing the loader build. The test array is excluded from this project.
- A host C++ test fed the simulated responses into the sketch’s parsing and display code. All 2,048 cases matched the expected LCD text. The longest row used 15 characters. All 81,920 single-bit changes across the five meaningful reply bytes were rejected.
- Browser tests with simulated endpoints checked input controls, operation selection, unary operations, error feedback and the layout. The local header converter preserved the test bytes.

Renesas device placement, routing, timing closure, bitstream generation and operation on physical hardware remain unverified. Use the FPGA tools and the board checks above before the lab demonstration.
