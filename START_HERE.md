# Wi-Fi controlled 4-bit ALU on Vicharak ShrikeFi

## Complete project prompt

Help me build, test and explain my S6 ECE VLSI microproject using the Vicharak ShrikeFi board. Continue from the supplied Verilog and Arduino C++ code. Guide me step by step on Windows 11. Explain where to click, what to enter, what successful output looks like and how to diagnose errors. Preserve the hardware design when debugging. Ask for a screenshot or the first error if a software window differs.

Use the onboard ESP32-S3 to create a local Wi-Fi network and serve a phone-friendly web page. Let me enter A and B as decimal whole numbers from 0 through 15, preview their four binary digits, select an operation and tap Send to FPGA. Disable B for unary operations. Use the phone for inputs and request status. Show the answer, all five flags and errors on a 16×2 HD44780 LCD with a four-pin I²C backpack.

Use the onboard Renesas SLG47910V Rev BB FPGA for all arithmetic, logic and status flags. Implement ADD, SUB, AND, OR, XOR, NOT A, logical shift left by one and logical shift right by one in opcode order 000 to 111. Keep the low four result bits. Return carry, borrow, zero, negative and signed overflow. For subtraction, carry means no borrow. Display both binary and unsigned decimal output. Distinguish valid carry and signed overflow from malformed input or communication errors. Never substitute an ESP32 calculation for a missing FPGA reply.

Use the board’s existing SPI lines, mode 0 and MSB first. Keep the supplied seven-byte transaction format, echo checks and complementary reply bytes. Select GPIO17 for SDA and GPIO18 for SCL on the ESP32-S3. Use a bidirectional level shifter for a 5 V backpack with 5 V pull-ups. Keep the FPGA startup pins free.

## Diagram and data flow

![Original block diagram](ShrikeFi_ALU_Block_Diagram.png)

1. The phone sends the inputs and opcode to the ESP32-S3 over Wi-Fi.
2. The ESP32-S3 rejects invalid inputs and displays an error on the LCD. Valid commands go to the FPGA over SPI MOSI.
3. The FPGA computes the result and flags and returns them over SPI MISO.
4. The ESP32-S3 validates the reply and writes two rows to the LCD over I²C. A failed check displays a communication error.

## Resume here

Start with the Renesas FPGA build. The software simulations and Arduino compilation passed. The actual FPGA bitstream, Renesas timing reports and physical board tests remain pending. Do not assume that a successful simulation proves hardware operation.

In Go Configure Software Hub choose Develop → ForgeFPGA Workshop → ForgeFPGA → SLG47910V (Rev BB). Create a new project named ShrikeFi_ALU. Use the [project settings screenshot](https://raw.githubusercontent.com/vicharak-in/shrike/main/docs/images/bitstream_gen/project_setting.png). Double-click the blue FPGA Core. Under Source Code → Custom Code open main.v, replace the template with the entire supplied Verilog and choose Save All. Click Synthesize. Wait for the green check before opening I/O Planner.

Use the CLK and OSC_ctrl filters first, then GPIO. Double-click the blank PORT cell beside each FUNCTION and select the corresponding signal from the table below. Keep the seven assignments. The LED pins in the vendor’s example belong to its blink demo. Click Save All and Generate Bitstream. Continue with the offline header converter and Arduino upload described below.

- [Device selection](https://raw.githubusercontent.com/vicharak-in/shrike/main/docs/images/bitstream_gen/fpga_selection.png)
- [Clock assignments](https://raw.githubusercontent.com/vicharak-in/shrike/main/docs/images/bitstream_gen/clk_io_map.png)
- [Illustrated guide](https://vicharak-in.github.io/shrike/generating_your_first_bitstream.html)

