# Research, finalized: AllStarLink radioless node client on the ESP32-S3-Touch-LCD-3.49

Supersedes the feasibility note `Reference-Docs-Txt/AllStar-Radioless-Node-ESP32-Feasibility.md` (2026-12-18), which stays as the
original record. Status of every claim below is marked: **[built]** implemented and tested on the host, **[spec]** taken from the
protocol documents or Asterisk behaviour from memory and not yet seen on a live node, **[hw]** needs the board.

## Verdict
Feasible, and now mostly built. The board has what a client-style node needs (dual-core S3, Wi-Fi, PSRAM, two mics, speaker
codec, touch). There is no open-source ESP32 IAX2 client, so the IAX2 stack in `firmware/src/iax/` is written from RFC 5456 and
tested against an independent mock hub. The open risk is not feasibility but **interoperability with a real ASL3 node**, which
this work could not exercise (no network access to one, no hardware run). Section "Checks still to do" lists them.

## What "radioless client" means here
The device places an **outbound IAX2 call** to an AllStarLink node (or hub) and then behaves like a user of that node:

| User action | On the wire |
|---|---|
| enter node number, press Connect | DNS lookup of `<node>.nodes.allstarlink.org`, IAX2 `NEW` (CallToken, MD5 auth) to that address |
| Disconnect | IAX2 `HANGUP` |
| TALK pressed | CONTROL frame `RADIO_KEY`, then 20 ms ulaw voice frames, then `RADIO_UNKEY` |
| far end talks | `RADIO_KEY` / voice / `RADIO_UNKEY` from the node: RX indicator, jitter buffer, speaker |
| keypad while connected | IAX2 DTMF frames (begin, end), for app_rpt functions such as `*3<node>` on a hub |
| Mute | local: the microphone sends silence (a transmission stays keyed), the speaker is unaffected |

Both ways of using a node are covered by the same call: **node-to-node style** (call node N directly, user `radio`, usually no
secret) and **hub/iaxRpt style** (call a hub's extension with an IAX user and secret, then control it with DTMF). The only
difference is the configuration (`iaxUser`, `iaxSecret`, `hubHost`).

**App Authentication (ASL002; replaces the legacy Web Transceiver login, retired by AllStarLink on 2027-06-03)** **[built; worked on hardware against the live portal and a public ASL3 node on 2026-12-18]**: with
`authMode=1` the device needs no node. Before each call, `net/AppAuth.cpp` POSTs `{"username","password","client-id"}` (portal callsign,
website password, a UUIDv4 made once and kept in NVS) to `https://api.allstarlink.org/v1/appauth/request` and gets a one-use token
(`auth-token`, SHA-256 hex, valid 1 day, 3 live per client-id/user, 1 request/s). The IAX2 `NEW` is shaped for ASL3's `[allstar-public]`
context (read from the test node's `extensions.conf`, 2026-12-19): user `allstar-public`, MD5 secret `allstar` (for one node whose secret was changed, `iaxSecret` is sent only when the called node equals the Station node number), **no CALLED_NUMBER** (that context
has only extension `s`; an empty or present called number gives "No such context/extension"), the **target node as CALLING_NUMBER** (the
dialplan does `Rpt(${CALLERID(num)},X)`), CALLING_NAME = `TOKEN/CALLSIGN`. The node validates the token with
`api.allstarlink.org/v1/appauth/validate`. Earlier builds sent no user, called = node, calling = `0`; that worked on a public node but is
rejected by a stock ASL3 node (ACCEPT, then a bare HANGUP). Token requests are paced (`appauth::Throttle`: 1.1 s apart, back-off 10 s doubling to 5 min after an HTTP 429) to stay inside the API's 1/s per client-id limit. **Verified 2026-12-23 on build 1.1.118 against a local ASL3 test node (stock `[allstar-public]` ASL002 dialplan): a real token from the portal was accepted, the link came up (RTT 47 ms, voice received), and repeated connect/disconnect cycles and a rapid redial raised no 429** the test node reached the "bad token" branch


**Legacy Web Transceiver fallback** **[built 2026-12-23, untested against a real ASL2 node]**: while AllStarLink still accepts the old login (to about 2027-06-03),
a call the node refused (bare HANGUP, or a REJECT with no reason, before the call is up or within 5 s of ACCEPT) is retried once with the
legacy token: `POST https://www.allstarlink.org/api/v2/auth-wt-legacy.php {"username","password"}` -> `{"status":"OK","auth":1,"token":"<12 chars>"}`.
The legacy NEW is the pre-ASL3 shape: called = node, calling = `0`, no user, CALLING_NAME = the bare token (no `/CALLSIGN`: a longer name
is read as the AppAuth form). The node number is remembered in RAM, so the next call to it goes straight to the legacy login once a legacy call
has held for 6 s. Config `legacyFallback` (default on); the display shows "Connected-WT"; `/api/status` has `auth=legacy`. The shape is inferred
from the ASL002 text and the older builds, not from an ASL2 dialplan: check it on the first real ASL2 node.

**Why standard mode fails on LAN/NAT:** a call with no secret is checked by `app_rpt` after ACCEPT: the calling number must be a node in the
ASL directory and its registered IP must equal the packet's source IP, else a bare HANGUP follows (node log: "Reported node N cannot be found",
"Node N IP a does not match link IP b", "Trying to link to self?"). The firmware reports this as "Node refused our node number/IP"
(AppAuth mode: "Node refused sign-in token").


Not in v1, by decision: inbound calls (needs port forwarding; the optional HTTP registration only makes the node number resolve
to this device), GSM/other codecs (ulaw only), VOX, echo cancellation, a hub-style multi-link, encryption of the IAX2 stream.

## Protocol facts the implementation relies on
Sources: RFC 5456 (draft-guy-iax), the ASL "iax auth" / "iax.conf" / "iaxreg" pages (as listed in the feasibility note), and
Asterisk's `chan_iax2` behaviour. All **[built]** against the mock hub; the byte layouts below were written twice (C++ firmware,
Python hub) from the same sources, so a layout error would have to be made the same way twice to pass.

- **Transport:** UDP, port 4569. The client binds 4569 locally (falls back to any port), so NAT keeps one mapping.
- **Full frame header (12 bytes):** `F|scall(15)`, `R|dcall(15)`, timestamp ms (32), OSeqno, ISeqno, frame type, `C|subclass(7)`.
  **Mini frame (4 bytes):** `0|scall(15)`, low 16 bits of the timestamp. Subclass values above 0x7F are sent as `0x80|log2`.
- **Sequencing:** every full frame except ACK, INVAL, TXCNT, TXACC, VNAK (and CALLTOKEN) has an OSeqno and must be acknowledged,
  either by an ACK or by any later frame whose ISeqno passes it. Unacknowledged frames are retransmitted with the R bit
  (250 ms, doubling, six tries); a gap in the peer's sequence is answered with VNAK.
- **CallToken** (required by current ASL): the first `NEW` carries an empty CALLTOKEN information element (id 54). The node answers
  with an IAX `CALLTOKEN` frame (subclass 40) holding a token; the client repeats the `NEW` with the token, same call number,
  sequence numbers reset to 0. *Asterisk's own client may allocate a new call number for the retry; the server does not tie the
  token to the call number, so either works* **[spec]**.
- **Authentication:** `AUTHREQ` carries AUTHMETHODS (1 plaintext, 2 MD5, 4 RSA), CHALLENGE (decimal string), USERNAME. The reply
  `AUTHREP` carries MD5_RESULT = lower-case hex of `md5(challenge || secret)`. Plaintext is answered only when the user has
  allowed it. RSA is not implemented.
- **Format:** ulaw is bit `0x04` in CAPABILITY and FORMAT. The peer's ACCEPT must name ulaw, otherwise the call is dropped.
- **Keying:** `CONTROL` subclass 12 = `RADIO_KEY`, 13 = `RADIO_UNKEY` (Asterisk `AST_CONTROL_RADIO_KEY/UNKEY`). app_rpt also
  offers a newer text-frame keying ("!NEWKEY!" handshake); the client ignores it and the node falls back to control frames
  **[spec]**.
- **Voice:** first frame of every talk spurt is a full frame, the rest mini frames; a full frame again when the 16-bit timestamp
  wraps (every 65.5 s). Timestamps advance 20 ms per frame from a base taken at key-down.
- **Keepalive:** the client PINGs every 10 s (also keeps the NAT mapping open) and answers PING / LAGRQ; 30 s of silence ends the call.
- **Node lookup:** the registry publishes `<node>.nodes.allstarlink.org` with a TXT record of `NAME=value` strings including
  `IP=` and `PORT=`, and an A record **[spec]**. The client reads IP and PORT from the TXT record and falls back to the A record
  and port 4569. A configured `hubHost` bypasses the lookup.
- **HTTP registration** (optional): `POST https://register.allstarlink.org` with
  `{"port":4569,"data":{"nodes":{"<n>":{"node":"<n>","passwd":"<pw>","remote":0}}}}`, repeated every `refresh` seconds from the
  reply **[spec, weakest item]**. TLS is verified against the built-in CA bundle because the body carries the node password.

## Hardware findings (from the vendor schematics and datasheets)
- Audio: ES8311 DAC (I2C 0x18) and ES7210 ADC (0x40) are I2S slaves of the S3 (MCLK 7, BCLK 15, LRCK 46, DOUT 45, DIN 6), run
  here at 48 kHz / 16 bit stereo with MCLK = 256 x fs, a configuration the board is known to run. The 8 kHz telephone rate is made
  in software (6:1 FIR), so no new codec clock tables are needed **[hw]**.
- The two on-board mics are MIC1/MIC2 of the ES7210 (a "dual microphone array"); MIC3 hears the speaker amplifier and is the
  future echo reference. Which slot carries which mic was not settled by the vendor documents, so the mic channel is a setting (default both).
- The speaker amplifier is TCA9554 EXIO7; the battery latch EXIO6 must stay high; V1 and V2 boards differ in backlight pin and panel
  reset (detected at boot by counting TE pulses). All taken from the schematics.
- Cores: Wi-Fi and the network stack live on core 0, so the IAX task runs there; audio runs on core 1 at higher priority than the
  Arduino loop, which does the drawing.

## Decisions
1. **ulaw only, 8 kHz**, resampled from the codecs' 48 kHz. Simple, universal on ASL, 8 KB/s per direction.
2. **Half duplex while keyed** (speaker muted while TALK is down). This is the echo control of v1: with the mic next to the speaker
   it is the only reliable one without AEC. A headset on the speaker header would allow full duplex later.
3. **Outbound only.** No inbound NEW handling.
4. **No audio codec library, no ArduinoJson, no LVGL.** Small purpose-built pieces keep the image at 1.5 MB and make the protocol,
   DSP, drawing and UI portable and testable on the host.
5. **Settings live on a web page**, not on the 172 px screen; the screen holds only what is used during a call plus volume, mic
   gain, brightness and the talk mode.
6. **Independent code base**: nothing here imports or copies the sibling Phosphor project (see `docs/PROVENANCE.md`).

## Checks still to do (in this order)
1. Flash, confirm the screen, touch and both buttons (`/api/status` shows which codecs answered).
2. `Mic -> speaker test` (web page) with headphones: confirm the speaker path, then find which ES7210 slot is the mic.
3. Run `tools/mock_asl_hub.py` on a LAN PC, set `hubHost` to it, call from the device: signalling, TALK, echo through the jitter buffer.
4. Capture a real ASL3 session in Wireshark (the IAX2 dissector) and compare to the hub: CallToken retry, AUTHREQ methods, whether
   the node sends ANSWER/ACCEPT in the order assumed, `RADIO_KEY` behaviour, what the node expects in CALLED_NUMBER / CALLED_CONTEXT.
5. Call a private test node, then a public one. Tune `iaxUser` / context for the node's `iax.conf` stanza.
6. Registration against allstarlink.org with a real node account.
7. Listen: jitter buffer depth over Wi-Fi, clipping at the limiter, mic gain, sidetone/echo with the speaker at normal volume.
