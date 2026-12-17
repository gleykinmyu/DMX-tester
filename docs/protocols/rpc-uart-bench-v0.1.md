# Physical RPC bench (opt-in)

Build the matching erpcgen and run tools/generate_rpc.py before PlatformIO.
The default firmware does not touch inter-CPU UART pins. Enable
CONFIG_DMX_RPC_UART_PROBE=y in the local build's sdkconfig and rebuild
both images only after confirming the wiring. Proposed setup: display UART0
GPIO43 TX / GPIO44 RX; engine UART1 GPIO4 TX / GPIO35 RX; cross TX/RX plus
common ground, 921600 8N1. The display console must remain USB Serial/JTAG
or disabled. Engine UART0 remains the console. No physical DMX output.

Three tasks: owner (UART RX/COBS/router/TX plus two mailbox operations),
server, and client. Static FreeRTOS tasks and single-producer single-consumer
mailboxes; no stack pointers or allocating packet storage. Client and server
each own one codec and message buffer. Only owner touches LinkPump and
RpcChannel. Worker waits are finite, and abandoned mailbox operations
are reclaimed by the owner. Driver installation still allocates ESP-IDF
startup UART RX/event storage. UART TX uses nonblocking FIFO copies and a
200 ms deadline; initial worker wake-up uses one RTOS tick (not final
throughput or latency tuning).

The client echoes a sequence number and reads the peer boot ID once per
second. Verify both consoles show READY, successful echo and peer boot ID,
unplug/replug link, reset either MCU mid-call, then verify recovery and
different peer boot ID. Measure both stack high-water marks, UART overflow,
and real throughput before enabling streams. The generated boot self-test
is separate and cannot substitute for this physical test.
