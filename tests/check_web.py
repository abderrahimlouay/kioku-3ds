#!/usr/bin/env python3
"""Talks to the console's web server as browsers do, and as strangers might: check_web.py SERVER WORK"""
import http.client, os, random, shutil, socket, subprocess, sys, threading, time
from urllib.parse import quote
server, work = os.path.abspath(sys.argv[1]), os.path.join(os.path.abspath(sys.argv[2]), 'web'); shutil.rmtree(work, ignore_errors=True)
inc, out = work + '/in', work + '/out'; os.makedirs(inc); os.makedirs(out); port = random.randrange(20000, 40000); checks = wrong = 0
def check(ok, *what):
    global checks, wrong; checks += 1
    if not ok: wrong += 1; print('line %d:' % sys._getframe(1).f_lineno, *what)
def start(lang=0):
    p = subprocess.Popen([server, str(port), inc, out, str(lang)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True); check(p.stdout.readline() == 'ready\n'); return p
def ask(method, path, body=None, **k):
    c = http.client.HTTPConnection('127.0.0.1', port, timeout=8); c.request(method, path, body, k.get('headers', {})); r = c.getresponse(); d = r.read(); c.close(); return r.status, d, r
def raw(data, wait=True):
    s = socket.create_connection(('127.0.0.1', port), 5); s.sendall(data)
    if not wait: return s
    s.shutdown(socket.SHUT_WR); r = b''
    try:
        while (x := s.recv(4096)): r += x
    except OSError: pass
    s.close(); return r
random.seed(5); big = random.randbytes(7_000_001); open(out + '/العربية & 1.apkg', 'wb').write(big); open(out + '/secret.txt', 'w').write('x'); open(work + '/outside.apkg', 'w').write('no')
p = start()
s, d, r = ask('GET', '/4821'); check(s == 301 and r.getheader('Location') == '/4821/', s)
s, d, _ = ask('GET', '/4821/'); page = d.decode(); check(s == 200 and 'Send decks' in page and 'secret' not in page and '&amp; 1.apkg' in page and quote('العربية & 1.apkg') in page, s, page[-900:])
s, d, _ = ask('GET', '/4821/get/' + quote('العربية & 1.apkg')); check(s == 200 and d == big, s, len(d))
for n, data in (('Deck one.apkg', big), ('مفردات.APKG', b'x'), ('words.txt', b'a\tb\n' * 9000)):
    s, d, _ = ask('POST', '/4821/put/' + quote(n), data); check(s == 200 and open(inc + '/' + n, 'rb').read() == data, n, s, d)
s, d, _ = ask('POST', '/4821/put/words.txt', b'new'); check(s == 200 and open(inc + '/words.txt', 'rb').read() == b'new')
# nothing leaves the folders, and only decks come in
have = sorted(os.listdir(inc))
for n in ('../outside.apkg', '..%2Foutside.apkg', '%2e%2e%2foutside.apkg', '..%5Coutside.apkg', '%2Fetc%2Fpasswd', '.hidden.apkg', 'a%00.apkg', 'a%0d%0a.apkg', 'sd:x.apkg', 'a%3Fb.apkg', '%', '%4', '%zz.apkg', '%-1.apkg', '%ff%fe.apkg', 'x' * 400 + '.apkg', '', 'end.', 'x.apkg%20'):
    check(ask('GET', '/4821/get/' + n)[0] == 404, 'get', n); check(ask('POST', '/4821/put/' + n, b'z')[0] == 400, 'put', n)
for n in ('boot.firm', 'x.3dsx', 'x.cia', 'apkg', 'x.apkg.exe', 'collection.db'): check(ask('POST', '/4821/put/' + n, b'z')[0] == 400, n)
check(ask('POST', '/4821/put/x.apkg', b'')[0] == 411); check(b' 411 ' in raw(b'POST /4821/put/x.apkg HTTP/1.1\r\nContent-Length: -5\r\n\r\n')); check(b' 411 ' in raw(b'POST /4821/put/x.apkg HTTP/1.1\r\nContent-Length: 99999999999\r\n\r\n'))
check(ask('PUT', '/4821/put/x.apkg', b'z')[0] == 404 and ask('DELETE', '/4821/')[0] == 404)
check(sorted(os.listdir(inc)) == have, os.listdir(inc)); check(ask('GET', '/1234/')[0] == 404 and ask('GET', '/')[0] == 404 and ask('GET', '/48210/')[0] == 404)
# a line that breaks leaves nothing behind; a second file waits its turn
s1 = raw(b'POST /4821/put/half.apkg HTTP/1.1\r\nContent-Length: 1000000\r\n\r\n' + b'q' * 5000, False); time.sleep(.1)
check(os.path.exists(inc + '/wifi.part') and ask('POST', '/4821/put/other.apkg', b'z')[0] == 409); s1.close(); time.sleep(.1); check(sorted(os.listdir(inc)) == have, os.listdir(inc))
# the header in small pieces, more bytes than promised, silent lines as browsers open them
s1 = socket.create_connection(('127.0.0.1', port), 5)
for x in (b'POST /4821/put/slow.txt HT', b'TP/1.1\r\ncontent-LENGTH:  6\r', b'\n\r', b'\nab', b'cdefGARBAGE'): s1.sendall(x); time.sleep(.03)
check(b' 200 ' in s1.recv(500)); s1.close(); check(open(inc + '/slow.txt').read() == 'abcdef')
idle = [socket.create_connection(('127.0.0.1', port), 5) for i in range(9)]; t = time.time(); check(ask('GET', '/4821/')[0] == 200 and time.time() - t < 3, 'idle', time.time() - t); [i.close() for i in idle]
got = []; ts = [threading.Thread(target=lambda: got.append(ask('GET', '/4821/get/' + quote('العربية & 1.apkg'))[1] == big)) for i in range(3)]; [t.start() for t in ts]; [t.join() for t in ts]; check(got == [True] * 3, got)
# noise
check(b' 431 ' in raw(b'GET /' + b'a' * 9000)); base = b'POST /4821/put/n.txt HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n\r\nabcd'
for i in range(400):
    b = bytearray(base)
    for j in range(1 + i % 9): b[random.randrange(4, 6) if i % 40 == 0 else random.randrange(20, len(b))] = random.randrange(256)
    raw(bytes(b[:random.randrange(1, len(b) + 1)] if i % 3 == 0 else b))
check(ask('GET', '/4821/')[0] == 200, 'after noise'); check(all(not f.startswith('.') and '/' not in f and f.endswith(('.txt', '.apkg', '.APKG')) for f in os.listdir(inc)), os.listdir(inc))
p.terminate(); o, e = p.communicate(timeout=5); check('stopped 0' in o and not e, o, e[:2500])
# guessing the code closes the door
p = start(2); check('dir="rtl"' in ask('GET', '/4821/')[1].decode())
try:
    for i in range(200): ask('GET', '/%04d/' % i)
except OSError: pass
o, e = p.communicate(timeout=5); check('stopped 1' in o and i <= 101 and not e, i, o, e[:1500])
print('web: %d checks, %d wrong' % (checks, wrong)); sys.exit(wrong > 0)
