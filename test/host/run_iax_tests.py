#!/usr/bin/env python3
"""Runs the firmware's IAX2 client (test/host/build/iax_cli) against the independent mock hub (tools/mock_asl_hub.py)."""
import os, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
from mock_asl_hub import Hub

CLI = os.path.join(HERE, 'build', 'iax_cli')
fails = 0


def check(name, cond, detail=''):
    global fails
    print(('  ok   ' if cond else '  FAIL ') + name + ('' if cond else f'   {detail}'))
    if not cond:
        fails += 1


def run(hub, called, calling, user, secret, scenario, *extra, timeout=30):
    r = subprocess.run([CLI, '127.0.0.1', str(hub.port), called, calling, user, secret, scenario, *extra],
                       capture_output=True, text=True, timeout=timeout)
    return r.stdout


def names(hub):
    return [e[0] for e in hub.events]


def scenario(title, **hubargs):
    print(title)
    hub = Hub(**hubargs)
    hub.start()
    return hub


# 1. CallToken + MD5 auth + a talk spurt with echo
hub = scenario('md5 auth with CallToken, talk and echo', secret='s3cret', auth='md5')
out = run(hub, '1999', '55555', 'radio', 's3cret', 'talk')
hub.stop()
ev = names(hub)
check('calltoken issued then NEW accepted', 'calltoken_issued' in ev and 'new' in ev)
check('md5 response accepted', 'auth_ok' in ev and 'accepted' in ev, ev)
new = [d for n, d in hub.events if n == 'new'][0]
check('NEW carries called/calling/user/name/ulaw', 'called=1999' in new and 'calling=55555' in new and 'user=radio' in new
      and 'name=TESTCALL' in new and 'fmt=4' in new, new)
check('client connected', 'CLI connected 1' in out, out)
check('dtmf begin/end seen', ('dtmf_begin', '5') in hub.events and ('dtmf_end', '5') in hub.events, hub.events)
check('key then unkey', 'key' in ev and 'unkey' in ev and ev.index('key') < ev.index('unkey'))
unkey = [d for n, d in hub.events if n == 'unkey'][0]
check('all 60 voice frames reached the hub', unkey == 'voice_frames=60', unkey)
check('text delivered', ('text', 'hello') in hub.events)
echo = [l for l in out.splitlines() if l.startswith('CLI echo')][0]
kv = dict(p.split('=') for p in echo.split()[2:])
check('echo came back and played (jitter buffer)', int(kv['voice']) >= 55 and int(kv['played']) >= 40, echo)
check('remote key/unkey reported', int(kv['keys']) >= 1 and int(kv['unkeys']) >= 1, echo)
check('clean hangup', ('hangup', 'Normal Clear') in hub.events and 'CLI end Disconnected' in out, out)

# 2. wrong secret
hub = scenario('wrong secret is rejected', secret='s3cret', auth='md5')
out = run(hub, '1999', '55555', 'radio', 'nope', 'talk')
hub.stop()
check('auth_bad logged and call ended', 'auth_bad' in names(hub) and 'CLI connected 0' in out and 'CLI end Authentication failed' in out, out)

# 3. no CallToken, no auth (older node)
hub = scenario('no CallToken, no auth', calltoken=False, auth='none')
out = run(hub, '2000', '1234', '', '', 'talk')
hub.stop()
check('connects without calltoken or auth', 'CLI connected 1' in out and 'calltoken_issued' not in names(hub) and 'auth_ok' not in names(hub), out)

# 4. plaintext only: refused by default, allowed on request
hub = scenario('plaintext auth is opt-in', secret='pw', auth='plain')
out = run(hub, '2000', '1234', 'u', 'pw', 'talk')
check('refused without opt-in', 'CLI connected 0' in out and 'Unsupported authentication' in out, out)
out = run(hub, '2000', '1234', 'u', 'pw', 'talk', 'plaintext')
hub.stop()
check('accepted with opt-in', 'CLI connected 1' in out and ('auth_ok', 'plain') in hub.events, out)

# 5. lossy hub: 25 % of client frames never arrive, retransmission gets the signalling through
hub = scenario('retransmission over a lossy link', secret='s3cret', auth='md5', drop=0.25)
out = run(hub, '1999', '55555', 'radio', 's3cret', 'talk')
hub.stop()
ev = names(hub)
check('call set up, keyed and unkeyed despite loss', 'CLI connected 1' in out and 'key' in ev and 'unkey' in ev, out)
check('client retransmitted', 'retransmits=0' not in out, out)

# 6. nobody home
print('no answer')
import socket
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(('127.0.0.1', 0))
class Dead: port = s.getsockname()[1]
t0 = time.time()
out = run(Dead, '1999', '55555', 'radio', 'x', 'talk')
check('gives up with "No response"', 'CLI end No response' in out, out)
check('within ~8 s', time.time() - t0 < 10, time.time() - t0)

# 7. the far end hangs up
hub = scenario('remote hangup', auth='none')
import threading
def later():
    time.sleep(1.2)
    hub.hangup_all('Node busy')
threading.Thread(target=later, daemon=True).start()
out = run(hub, '1999', '55555', '', '', 'remote_hangup')
hub.stop()
check('client reports the far end cause', 'CLI end Node busy' in out, out)

# 8. Web Transceiver / App Authentication as ASL3's [allstar-public] expects it: user allstar-public (MD5, secret "allstar"),
#    NO called number (the dialplan has only extension "s"), the target node as the calling number, TOKEN/CALLSIGN as the name
hub = scenario('web transceiver login: public user, token in the caller name, node in the calling number', secret='allstar', auth='md5')
wt_name = 'ab' * 32 + '/KD4Z'
os.environ['IAX_CALLING_NAME'] = wt_name
out = run(hub, '', '1999', 'allstar-public', 'allstar', 'talk')
del os.environ['IAX_CALLING_NAME']
hub.stop()
new = [d for n, d in hub.events if n == 'new']
check('connects', 'CLI connected 1' in out, out)
check('NEW has no called number, node as calling number, public user, whole token name',
      len(new) == 1 and f'called= calling=1999 user=allstar-public name={wt_name} fmt=4' in new[0], new)

# 9. accepted, then hung up with no cause: reported as a refusal, not as an ordinary remote hangup
hub = scenario('accept then bare hangup', auth='none')
threading.Thread(target=lambda: (time.sleep(1.0), hub.hangup_all('')), daemon=True).start()
out = run(hub, '1999', '55555', '', '', 'remote_hangup')
hub.stop()
check('reported as refused after accept', 'CLI end Refused after accept' in out, out)

print('\n%s' % ('ALL PASSED' if not fails else f'{fails} FAILED'))
sys.exit(1 if fails else 0)
