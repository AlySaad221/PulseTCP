# Pulse | TCP Proxy with Observability

## Quick demo on Windows x64

Open bin\PulseTCP.exe. Choose **Start proxy**, then **Run traffic test**. The local client makes 32 real HTTP requests over TCP. The green and violet lines show bytes forwarded per second in each direction. Look for **Verified** in the event log. A completed demo normally returns to zero active connections.

You can also visit http://127.0.0.1:9080/ while Demo is running. Change the URL if you change the local port. The demo server uses an automatically allocated loopback port.

## Custom forwarding

Stop the proxy, switch from Demo to Custom, and enter the numeric IPv4 address and port of your TCP service. Example: run a local web server on 8080 and set 127.0.0.1 as the target, 8080 as the target port and 9080 as the local port. Connect your client to 127.0.0.1:9080. The listener only accepts clients on this computer. This is a fixed TCP forwarder, with no SOCKS negotiation, DNS lookup or TLS termination. The demo client is disabled in Custom mode.

## Build and test

Open the project folder or PulseTCP.code-workspace in VS Code. Use the Microsoft C/C++ extension and MSYS2 UCRT64 GCC/GDB installed under C:\msys64\ucrt64\bin. Close a running copy before rebuilding.

- F5 builds and debugs. Ctrl+Shift+B builds only.
- Terminal > Run Task > Run Pulse builds and launches.
- Terminal > Run Task > Test Pulse runs the integration tests using loopback port 19080. They cover the demo, binary data across eight simultaneous connections, half-close, byte counts, invalid routes, a port conflict and an unreachable target.
- From PowerShell use .\build.cmd and .\tests\run.cmd.

## Implementation

- src/main.c draws the Win32 dashboard using GDI and samples counters twice per second.
- src/proxy.c accepts connections, establishes nonblocking upstream sockets and uses select to multiplex up to 96 sessions. Each direction has a 16 KiB buffer. Partial sends keep the remaining bytes queued. A clean EOF shuts down only that direction.
- src/proxy.h defines the public API and metrics. A shared lock protects the snapshot. Upload counts bytes sent upstream. Download counts bytes sent to clients. These counters exclude TCP/IP headers.
- src/demo.inc implements the local HTTP fixture and the test client in C.
- The mouse wheel scrolls the latest 64 events. Starting a new session resets metrics. Stop closes active sessions. The connect timeout is 8 seconds and the idle timeout is 5 minutes. Payloads are not written to the log.

If the local port is in use, choose a different one. WSA 10061 usually means the target refused the connection. WSA 10013 means access was denied. Check the selected port and whether your environment permits loopback networking.
Run .\tests\offline.cmd to exercise the actual pump with simulated sockets, including partial writes, temporary blocking, independent EOFs and event rollover.
