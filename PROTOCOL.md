# DMXino IP control protocol

Configure the controller's network before pairing. [Wi-Fi setup instructions](README.md#wi-fi-setup-and-control-protocol)

## HTTP transport

In station mode, connect over HTTP on port 80 to the numeric IPv4 address shown on the OLED. Both modes accept clients on their respective local subnets and require the numeric address in the HTTP `Host` header. Use HTTP/1.1 with `Content-Length` and `Content-Type: application/octet-stream` for the binary control requests. This firmware build requires no certificates.

## Pairing and session keys

The controller stores a six-digit code in LittleFS the first time it successfully joins an SSID. The same SSID reuses its code, including any leading zeros. The code is used in [SPAKE2-P256-SHA256-HKDF-HMAC](https://www.rfc-editor.org/rfc/rfc9382.html) to establish session keys. Each exchange uses fresh random scalars and proves that both parties know the code. The PIN and session keys stay off the wire.

| Request | Body | Successful response |
|---|---|---|
| `POST /v2/pair/start` | Client's 65-byte SPAKE2 point, `pA` | `200`, controller's 65-byte point, `pB` |
| `POST /v2/pair/finish` | Client's 32-byte confirmation, `cA` | `200`, controller's 32-byte confirmation, `cB` |
| `POST /v2/control` | Encrypted command packet | `200`, encrypted result packet |

Use the RFC 9382 P-256 points M and N. The client is role A with ASCII ID `client`. The controller is role B with ASCII ID `controller`. Use the ASCII string `DMXino v2` as SPAKE2 associated data. Encode P-256 points as uncompressed SEC1 and scalars as fixed-size 32-byte big-endian values. Derive scalar `w` as the first SHA-256 digest of the concatenation `ASCII("DMXino v2 PIN") || ASCII(six-digit PIN) || uint8(counter)` that represents an integer in `[1, n-1]`, where `n` is the P-256 group order and the counter starts at zero. The confirmation KDF uses HKDF-SHA256 with an absent salt and the info `ConfirmationKeysDMXino v2`. Use HMAC-SHA256 over the RFC 9382 transcript for both confirmations.

The client must verify `cB` before sending a control command. Expand the RFC's 16-byte `Ke` to 64 bytes using HKDF-SHA256 with an absent salt and ASCII info `DMXino v2 traffic keys`. The first 32 bytes protect requests and the last 32 protect responses. Each pairing has eight seconds to complete from the same source IP. The controller allows one start per second and up to five starts before a two-minute wait. A wrong proof returns `401`. A controller with a recent NOOP or pending exchange returns `409` on a new start. Rate limiting returns `429`. A successful pairing replaces the previous session. Revocation, a change of network address or mode, and reboot clear session keys.

## Encrypted commands

Use [ChaCha20-Poly1305](https://www.rfc-editor.org/rfc/rfc8439.html#section-2.8) with each direction's key. All command integers are unsigned and big-endian. The HTTP body is a four-byte packet sequence followed by ciphertext and the 16-byte tag. Use the four sequence bytes as AEAD associated data and prepend eight zero bytes to the sequence for the 12-byte nonce. Start at sequence 1 and increase it on every request. The server rejects unauthenticated packets and stale packet sequences with HTTP `401`, and sends authenticated replies with the corresponding request sequence. Verify the reply sequence and authentication tag before reading its result. Send one request at a time. The controller closes idle HTTP connections after about 2.5 seconds. Reconnect as needed and use a fresh packet sequence if a response is lost. Pair again before the packet sequence would wrap. HTTP paths, sizes, and timing are visible on the network.

The decrypted request starts with a one-byte operation. A decrypted response starts with a one-byte result code followed by data if the result is zero. Result codes are `0` success, `1` invalid arguments, `2` unknown operation, `3` non-increasing NOOP sequence, and `4` DMX unavailable.

| Operation | Request bytes after operation | Response bytes after success code |
|---|---|---|
| `1` NOOP | 4-byte NOOP sequence | Empty |
| `2` Status | Empty | Flags byte, 4-byte completed frame count, 4-byte last NOOP sequence |
| `3` Read channel | 2-byte channel, 1–512 | 1-byte level |
| `4` Write channel | 2-byte channel, 1–512, then 1-byte level | Empty |
| `5` Read universe | Empty | 512 levels in channel order |
| `6` Write universe | 512 levels in channel order | Empty |
| `7` Blackout | Empty | Empty |
| `8` Revoke session | Empty | Empty |

Status flag bits 0, 1, and 2 indicate DMX ready, a NOOP within the last ten seconds, and any accepted NOOP during this session, respectively. The last NOOP sequence is meaningful when bit 2 is set. Channel levels are 0–255. The transmitter swaps updates at the next DMX frame boundary. Readback includes queued updates. DMX holds the accepted levels through Wi-Fi loss; reset initializes all channels to zero.

Send a NOOP every few seconds with a strictly increasing NOOP sequence. During the ten seconds after a new NOOP, the OLED shows `REMOTE CONNECTED` and hides the IP and pairing code. When the timer expires the OLED shows the IP and pairing code again. Duplicate or stale NOOP sequences and other commands leave that timer unchanged.
