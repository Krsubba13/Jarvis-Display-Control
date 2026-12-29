# Security policy

Report issues against the latest stable release. Use **Security → Report a vulnerability** on GitHub if available. If private reporting is unavailable, open an issue requesting a private channel without disclosing technical details. Include the affected version, Windows build, expected behavior and an anonymized description when a private channel is established.

Never attach raw device lists, pairing responses, packet captures, full logs, registry exports, screenshots containing network addresses, or anything from the Jarvis application data directory.

## Google TV

Google TV discovery is unauthenticated. Pair only with a TV you can see. The on-screen code binds the pairing exchange to the keys of both peers. A stored SHA-256 public key pin is required on the control channel. A changed pin stops commands until you verify the TV and pair again. Client credentials and endpoint details are protected with per-user DPAPI in the DisplayControl/GoogleTV directory. Schannel uses a temporary Windows key container during a session. An abnormal process exit can leave a container behind. Never upload profile files, pairing codes or certificates.

## Trust boundaries

- Use TV control only on a trusted LAN. SSDP and device UUIDs are discovery and identification mechanisms. They cannot authenticate a network peer. WSS uses Windows certificate checks. After successful secure registration, the saved WSS marker blocks a later switch to WS for that UUID.
- First-time and legacy WS connections can transmit pairing keys in plaintext. This includes automatic reconnection for a saved WS television. Do not use the TV gateway on shared or hostile networks. Exit the app before joining an untrusted network. If exposure is suspected, revoke the pairing on the TV before pairing again on a trusted network.
- The per-user DPAPI store protects pairing keys at rest. Processes running as the same user may decrypt them. Preferences, selected device IDs, addresses and wake information are local application data and may be readable. Do not commit or share the profile.
- The installer is unsigned in 1.0.0. SHA-256 checks for mismatched files. A hash distributed alongside a binary cannot prove publisher identity. Keep Windows security checks enabled.
- Live hardware diagnostics can change settings. Use them only with permission and a way to restore the previous state.
