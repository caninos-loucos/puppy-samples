# ATB1113 UART bridge for PoodleToy

Transparent bidirectional UART bridge:

```text
PC USB-UART ↔ Puppy UART0 ↔ Puppy UART1 ↔ ATB1113 UART0
```

This application does not initialize `lib/atb1113`, parse frames, or add bytes. It forwards every byte received on either UART to the other UART unchanged. UART0 is dedicated to the binary stream: console, shell, printk, boot banner and logging are disabled in this application only.

## UART setup

- UART0 (PC): 115200, 8 data bits, no parity, 1 stop bit, no flow control.
- UART1 (ATB1113): 115200, 8 data bits, no parity, 1 stop bit, no flow control.
- RX and TX use Zephyr's interrupt-driven UART API. Two independent static 2048-byte SPSC rings absorb short scheduling/line bursts; TX interrupts drain the opposite side. If a ring fills, newest received bytes are dropped and its `overflow_bytes` counter increments. UART hardware error counts are retained in `pc_uart_errors` and `atb_uart_errors` for debugger inspection. There is no UART-level way to reliably detect a cable being unplugged.

The bridge does not implement XON/XOFF or RTS/CTS because the board's ATB link is configured without flow control. The ring is burst protection, not a way to absorb sustained throughput above the UART line rate.

## Build

From the `riscv-summit` west workspace root:

```sh
west build -p -b poodle-toy-v1 -d /tmp/atb1113_uart_bridge-build puppy-samples/atb1113_uart_bridge
```

The project targets `poodle-toy-v1`. It does not modify `atb1113_test`, `atb1113_demo`, the ATB firmware, or `lib/atb1113`.

## Use with the Python oscilloscope

1. Connect Puppy UART1 to ATB UART0 as in the existing setup.
2. Connect the PC USB-UART adapter to Puppy UART0 and common ground.
3. Flash the bridge application to the Puppy.
4. In the Python oscilloscope, select the PC adapter connected to Puppy UART0 at 115200 baud and choose a PoodleToy input A0–A5.
5. Connect and press Start. The oscilloscope maps the selected A input to its physical LRADC ID because it speaks the raw ATB UART protocol. The resulting ADC stream commands then pass unchanged through Puppy UART1, and ATB sample events return over the same path.

The oscilloscope defaults to A0, which sends physical LRADC2. This direct-UART mapping is separate from the `lib/atb1113` public API mapping; applications using that library must pass A0–A5 indices and must not translate them again.

The bridge itself emits no banners or diagnostic characters. Bytes are forwarded as received; packet framing, escaping, CRC, and sample slot indexes remain the ATB1113/Python endpoints' responsibility.

## Host test

```sh
./tests/run_host_tests.sh
```

The host test checks byte-for-byte forwarding in both directions with frame delimiter/escape values, ring wraparound, and overflow handling. It does not replace a physical UART integration test.
