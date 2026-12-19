#!/usr/bin/env python3
"""A tiny stand-in for an AllStarLink hub/node, for testing the ESPWaveStar IAX2 client without a real node.

Written independently of the firmware (struct.pack from the RFC 5456 field layout), so a mistake in the client's reading
of the frame format shows up as a failed test and not as two matching mistakes.

It speaks just enough IAX2: CallToken, MD5 / plaintext / no authentication, ACCEPT + ANSWER, ACKs, PING/PONG,
RADIO_KEY / RADIO_UNKEY, voice (ulaw), DTMF, text, HANGUP. Voice from the client is echoed back (keyed by RADIO_KEY).
Run it by hand and point the device at this machine:

    tools/mock_asl_hub.py --port 4569 --secret hunter2 --auth md5

Events are printed as `EVENT <name> <detail>` lines (and kept in Hub.events when used as a module).
"""
import argparse, hashlib, os, random, socket, struct, sys, threading, time

FT_DTMF_END, FT_VOICE, FT_CONTROL, FT_IAX, FT_TEXT, FT_DTMF_BEGIN = 1, 2, 4, 6, 7, 12
NEW, PING, PONG, ACK, HANGUP, REJECT, ACCEPT, AUTHREQ, AUTHREP, INVAL, LAGRQ, LAGRP, VNAK, CALLTOKEN = 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 18, 40
IE_CALLED, IE_CALLING, IE_USERNAME, IE_PASSWORD, IE_FORMAT, IE_AUTHMETHODS, IE_CHALLENGE, IE_MD5, IE_CAUSE, IE_CALLTOKEN, IE_CAPABILITY, IE_CALLING_NAME = 1, 2, 6, 7, 9, 14, 15, 16, 22, 54, 8, 4
ULAW = 4
UNSEQ = {(FT_IAX, ACK), (FT_IAX, INVAL), (FT_IAX, VNAK), (FT_IAX, CALLTOKEN)}


def parse_ies(b):
    out, i = {}, 0
    while i + 2 <= len(b):
        t, n = b[i], b[i + 1]
        out[t] = bytes(b[i + 2:i + 2 + n])
        i += 2 + n
    return out


def ie(t, data):
    if isinstance(data, str):
        data = data.encode()
    return bytes([t, len(data)]) + data


class Call:
    def __init__(self, addr, peer_call, my_call):
        self.addr, self.peer_call, self.my_call = addr, peer_call, my_call
        self.oseq = 0
        self.iseq = 0
        self.t0 = time.time()
        self.unacked = {}     # oseq -> [packet, next_time, tries]
        self.state = 'new'
        self.challenge = None
        self.user = ''
        self.keyed_by_client = False
        self.voice_sent_full = False
        self.rx_voice = 0
        self.mini_ts = 0


class Hub:
    def __init__(self, port=0, secret='', auth='md5', calltoken=True, echo=True, drop=0.0, node='1999', bind='127.0.0.1'):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind((bind, port))
        self.sock.settimeout(0.02)
        self.port = self.sock.getsockname()[1]
        self.secret, self.auth, self.calltoken, self.echo, self.drop, self.node = secret, auth, calltoken, echo, drop, node
        self.calls = {}       # (addr, peer_call) -> Call
        self.events = []
        self.running = False
        self.next_call = 100
        self.token_secret = os.urandom(8)
        self.lock = threading.Lock()

    # ---- helpers
    def event(self, name, detail=''):
        self.events.append((name, detail))
        print(f'EVENT {name} {detail}', flush=True)

    def token_for(self, addr):
        return hashlib.sha1(self.token_secret + f'{addr[0]}:{addr[1]}'.encode()).hexdigest()[:20]

    def ts(self, c):
        return int((time.time() - c.t0) * 1000)

    def send_full(self, c, ftype, sub, payload=b'', ts=None, track=True):
        seq = (ftype, sub) not in UNSEQ
        oseq = c.oseq
        pkt = struct.pack('>HHIBBBB', 0x8000 | c.my_call, c.peer_call, self.ts(c) if ts is None else ts, oseq, c.iseq, ftype, sub) + payload
        if seq:
            c.oseq = (c.oseq + 1) & 0xFF
            if track:
                c.unacked[oseq] = [pkt, time.time() + 0.3, 0]
        self.sock.sendto(pkt, c.addr)

    def send_ack(self, c, ts):
        pkt = struct.pack('>HHIBBBB', 0x8000 | c.my_call, c.peer_call, ts, c.oseq, c.iseq, FT_IAX, ACK)
        self.sock.sendto(pkt, c.addr)

    # ---- packet handling
    def handle(self, data, addr):
        if self.drop and random.random() < self.drop:
            self.event('dropped_rx')
            return
        if len(data) < 4:
            return
        if not data[0] & 0x80:   # mini frame (voice)
            scall = struct.unpack('>H', data[:2])[0] & 0x7FFF
            c = self.calls.get((addr, scall))
            if c and c.state == 'up':
                c.rx_voice += 1
                if self.echo and c.keyed_by_client:
                    self.echo_voice(c, data[4:], struct.unpack('>H', data[2:4])[0])
            return
        scall, dcall, ts, oseq, iseq, ftype, sub = struct.unpack('>HHIBBBB', data[:12])
        scall &= 0x7FFF
        dcall &= 0x7FFF
        retrans = bool(struct.unpack('>H', data[2:4])[0] & 0x8000)
        if sub & 0x80 and sub != 0xFF:
            sub = 1 << (sub & 0x1F)
        payload = data[12:]
        key = (addr, scall)
        c = self.calls.get(key)
        if ftype == FT_IAX and sub == NEW:
            if c is not None:       # retransmitted NEW
                self.send_ack(c, ts)
                return
            ies = parse_ies(payload)
            if self.calltoken:
                tok = ies.get(IE_CALLTOKEN)
                if tok is None or len(tok) == 0 or tok.decode(errors='ignore') != self.token_for(addr):
                    if tok is not None and len(tok) == 0 or tok is None:
                        self.event('calltoken_issued')
                        pkt = struct.pack('>HHIBBBB', 0x8000 | 1, scall, ts, 0, 1, FT_IAX, CALLTOKEN) + ie(IE_CALLTOKEN, self.token_for(addr))
                        self.sock.sendto(pkt, addr)
                    else:
                        self.event('calltoken_bad')
                    return
            self.next_call += 1
            c = Call(addr, scall, self.next_call)
            c.iseq = 1
            self.calls[key] = c
            c.user = ies.get(IE_USERNAME, b'').decode()
            self.event('new', f'called={ies.get(IE_CALLED, b"").decode()} calling={ies.get(IE_CALLING, b"").decode()} '
                              f'user={c.user} name={ies.get(IE_CALLING_NAME, b"").decode()} fmt={struct.unpack(">I", ies[IE_FORMAT])[0] if IE_FORMAT in ies else 0}')
            if self.auth == 'none':
                self.accept(c)
            else:
                c.challenge = str(random.randint(10**9, 10**10 - 1))
                methods = 2 if self.auth == 'md5' else 1
                c.state = 'auth'
                self.send_full(c, FT_IAX, AUTHREQ, ie(IE_USERNAME, c.user) + ie(IE_AUTHMETHODS, struct.pack('>H', methods)) + ie(IE_CHALLENGE, c.challenge))
            return
        if c is None:
            if dcall != 0 and not (ftype == FT_IAX and sub in (ACK, INVAL)):
                pkt = struct.pack('>HHIBBBB', 0x8000 | dcall, scall, ts, 0, 0, FT_IAX, INVAL)
                self.sock.sendto(pkt, addr)
            return
        # acknowledgements carried by iseq
        for o in list(c.unacked):
            if ((o - iseq) & 0xFF) >= 0x80:
                del c.unacked[o]
        seq = (ftype, sub) not in UNSEQ
        if seq:
            if oseq != c.iseq:
                if ((oseq - c.iseq) & 0xFF) >= 0x80:
                    self.send_ack(c, ts)    # duplicate
                else:
                    self.send_full(c, FT_IAX, VNAK, track=False)
                return
            c.iseq = (c.iseq + 1) & 0xFF
        self.dispatch(c, ftype, sub, payload, ts)

    def accept(self, c):
        c.state = 'up'
        self.send_full(c, FT_IAX, ACCEPT, ie(IE_FORMAT, struct.pack('>I', ULAW)))
        self.send_full(c, FT_CONTROL, 4)      # ANSWER
        self.event('accepted', c.user)

    def dispatch(self, c, ftype, sub, payload, ts):
        if ftype == FT_IAX:
            if sub == AUTHREP:
                ies = parse_ies(payload)
                ok = False
                if IE_MD5 in ies:
                    ok = ies[IE_MD5].decode() == hashlib.md5((c.challenge + self.secret).encode()).hexdigest()
                elif IE_PASSWORD in ies:
                    ok = ies[IE_PASSWORD].decode() == self.secret
                self.send_ack(c, ts)
                if ok:
                    self.event('auth_ok', 'md5' if IE_MD5 in ies else 'plain')
                    self.accept(c)
                else:
                    self.event('auth_bad')
                    self.send_full(c, FT_IAX, REJECT, ie(IE_CAUSE, 'Authentication failed'))
                return
            if sub == PING:
                self.send_full(c, FT_IAX, PONG, ts=ts)
                return
            if sub == LAGRQ:
                self.send_full(c, FT_IAX, LAGRP, ts=ts)
                return
            if sub == HANGUP:
                self.send_ack(c, ts)
                self.event('hangup', parse_ies(payload).get(IE_CAUSE, b'').decode())
                del self.calls[(c.addr, c.peer_call)]
                return
            self.send_ack(c, ts)
            if sub == ACK:
                return
            return
        self.send_ack(c, ts)
        if ftype == FT_CONTROL:
            if sub == 12:
                c.keyed_by_client = True
                self.event('key')
            elif sub == 13:
                c.keyed_by_client = False
                self.event('unkey', f'voice_frames={c.rx_voice}')
                if self.echo:
                    self.send_full(c, FT_CONTROL, 13)
        elif ftype == FT_VOICE:
            c.rx_voice += 1
            if self.echo and c.keyed_by_client:
                self.send_full(c, FT_CONTROL, 12)
                self.echo_voice(c, payload, ts & 0xFFFF)
        elif ftype == FT_DTMF_BEGIN:
            self.event('dtmf_begin', chr(sub))
        elif ftype == FT_DTMF_END:
            self.event('dtmf_end', chr(sub))
        elif ftype == FT_TEXT:
            self.event('text', payload.decode(errors='replace'))

    def echo_voice(self, c, data, ts16):
        if not c.voice_sent_full:
            c.voice_sent_full = True
            c.mini_ts = ts16
            self.send_full(c, FT_VOICE, ULAW, data, ts=ts16)
        else:
            self.sock.sendto(struct.pack('>HH', c.my_call, ts16 & 0xFFFF) + data, c.addr)

    def retransmits(self):
        now = time.time()
        for c in list(self.calls.values()):
            for o, e in list(c.unacked.items()):
                if now >= e[1]:
                    if e[2] >= 5:
                        del c.unacked[o]
                        continue
                    e[2] += 1
                    e[1] = now + 0.3
                    pkt = bytearray(e[0])
                    pkt[2] |= 0x80
                    self.sock.sendto(bytes(pkt), c.addr)

    def hangup_all(self, cause='Normal Clear'):
        for c in list(self.calls.values()):
            self.send_full(c, FT_IAX, HANGUP, ie(IE_CAUSE, cause))

    def run(self):
        self.running = True
        while self.running:
            try:
                data, addr = self.sock.recvfrom(2048)
                with self.lock:
                    self.handle(data, addr)
            except socket.timeout:
                pass
            with self.lock:
                self.retransmits()

    def start(self):
        t = threading.Thread(target=self.run, daemon=True)
        t.start()
        return t

    def stop(self):
        self.running = False


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--port', type=int, default=4569)
    ap.add_argument('--bind', default='0.0.0.0')
    ap.add_argument('--secret', default='')
    ap.add_argument('--auth', choices=['none', 'md5', 'plain'], default='md5')
    ap.add_argument('--no-calltoken', action='store_true')
    ap.add_argument('--no-echo', action='store_true')
    ap.add_argument('--drop', type=float, default=0.0, help='fraction of received datagrams to drop')
    a = ap.parse_args()
    hub = Hub(a.port, a.secret, a.auth, not a.no_calltoken, not a.no_echo, a.drop, bind=a.bind)
    print(f'mock hub on {a.bind}:{hub.port} auth={a.auth} calltoken={not a.no_calltoken}', flush=True)
    try:
        hub.run()
    except KeyboardInterrupt:
        pass
