# Wi-Fi reachability and connection-loop repair

The first live Wi-Fi attempt exposed two separate problems in the 0.7.0 implementation: the PC could not be reached under its current firewall profile, and a successful video session then stopped after approximately five seconds.

## Reachability

The phone's logs showed TCP connection timeouts to the PC's Tailscale address and then to its LAN/hotspot addresses. Windows reported the real Wi-Fi network as **Public**, while the installed addiDisplay firewall rules applied only to **Private** networks. Shared network membership therefore did not imply that inbound discovery/video traffic was allowed.

The address picker now ranks local Wi-Fi/Ethernet addresses with a gateway first, followed by hotspot addresses, ahead of VPN and /32 adapters. VPN choices remain available for explicit use. Regression fixtures include Tailscale, WireGuard, a Wi-Fi Direct hotspot, normal Wi-Fi, and invalid/non-unicast addresses.

Firewall setup retains the exact application path, **TCP 27184 / UDP 27185**, and **LocalSubnet** restriction. Private remains the default. The new **Allow this app on Public networks (local subnet only)** checkbox and installer `-AllowPublicNetworks` switch explicitly add Public-profile access. The selection is saved in Windows settings. Connection guidance on both apps explains the correct address and setup action.

Automatic approval review initially rejected applying Public-network access without explicit permission. The user subsequently authorized exactly that scope. Setup completed with Windows elevation; readback confirmed the two rules enabled for Private/Public. The network remained Public. An actual phone UDP request received the PC's discovery reply. A human-entered password was explicitly deferred by the user; existing TLS certificate pinning and the 256-bit paired credential remain required.

## Five-second reconnect loop

After reachability was restored, Android logged successful `wifi-tls` / hardware HEVC connections followed by a host stop approximately five seconds later. The native host set a five-second receive timeout for the hello, then reused that socket for a normally idle control-reader thread. A timeout in the reader marked the session stopped, causing the host to send Stop and the phone to reconnect.

The host now clears `SO_RCVTIMEO` only after a valid, authenticated hello for controlled TCP sessions. The hello remains bounded. An explicit Stop, socket EOF, or shutdown still ends the reader, and cleanup calls `shutdown(SD_RECEIVE)` to unblock it. TLS authentication, relay write deadlines, and the bounded encoder/copy buffers retain their existing limits. Android's normal host-stop message now refers to the display generically.

The native integration test now receives video continuously for at least seven seconds before issuing Stop. It failed against the old binary with `Native stream stopped while the authenticated control socket was idle`, then passed with the fixed binary, including acknowledged Stop and a surviving native listener. Existing encrypted transport/authentication and UI regressions also pass; both app builds succeed.

Selected live samples and final validation are recorded in [the repair report](reports/wifi-repair-2026-11-19.json). Local raw counters and private test fixtures remain under ignored `out/reports/`. No screenshots or optical output measurements are used for these checks.

The repaired Vivo received native 2404 × 1080 HEVC over `wifi-tls`, with no ADB reverse forwarding. Same-session samples progressed through 22.36, 30.51 and 38.60 seconds without restarting, and an extended sample reached **12,308 decoder outputs over 176.59 seconds**. The selected target was 90 FPS; the extended sample averaged about **69.70 decoder outputs/s**, so connectivity success does not establish sustained 90 FPS or optical presentation quality. Windows independently showed the established phone-to-PC LAN TCP connection. A fresh PC-hotspot test and the full live profile matrix were not repeated.

References: [Microsoft firewall rule scopes](https://learn.microsoft.com/en-us/powershell/module/netsecurity/new-netfirewallrule) and [Winsock socket options](https://learn.microsoft.com/en-us/windows/win32/winsock/sol-socket-socket-options).
