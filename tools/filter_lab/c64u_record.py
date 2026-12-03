#!/usr/bin/env python3
"""Records the audio stream of a C64 Ultimate 64 (the mixer output, digital) into a WAV.
Usage: c64u_record.py <host> <seconds> <out.wav>
The machine sends UDP packets (multicast 239.0.1.65, this computer joins the group) (2 byte sequence + 192 stereo 16 bit samples) to this computer, port 11001; the sample rate is about
47983 Hz (PAL) / 47940 Hz (NTSC). The WAV header says 48000; give the real rate to analyze.py (--rate-<name>=47983)."""
import socket, struct, sys, time, urllib.request, wave

host, secs, out = sys.argv[1], float(sys.argv[2]), sys.argv[3]
PORT = 11001
probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); probe.connect((host, 80)); me = probe.getsockname()[0]; probe.close()   # our address as the machine sees it
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 22)
sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
sock.bind(('', PORT)); sock.settimeout(1.0)
GROUP = '239.0.1.65'          # the machine's default target ("Stream Audio to"); a unicast address is refused by firmware 1.2.1 (Network Host Resolve Error)
sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton(GROUP) + socket.inet_aton(me))

def rest(cmd):
    r = urllib.request.Request('http://%s/v1/streams/audio:%s' % (host, cmd) + ('?ip=%s:%d' % (GROUP, PORT) if cmd == 'start' else ''), method='PUT')
    return urllib.request.urlopen(r, timeout=5).read().decode()

print('stream %s:%d, joined on %s ->' % (GROUP, PORT, me), rest('start'), flush=True)
data = bytearray(); last = None; lost = 0; npk = 0; t0 = None
try:
    while True:
        try: p = sock.recv(2048)
        except socket.timeout:
            if t0 and time.time() - t0 > secs: break
            continue
        if t0 is None: t0 = time.time()
        if len(p) != 770: continue
        seq = struct.unpack('<H', p[:2])[0]
        if last is not None and seq != (last + 1) & 0xFFFF:
            gap = (seq - last - 1) & 0xFFFF; lost += gap; data += bytes(768) * gap      # silence for what is missing: the timing stays right
        last = seq; data += p[2:]; npk += 1
        if time.time() - t0 > secs: break
finally:
    try: rest('stop')
    except Exception as e: print('stop:', e)
el = time.time() - t0 if t0 else 0
print('%d packets, %d lost, %.1f s of audio in %.1f s (%.0f Hz)' % (npk, lost, len(data) / 768 * 192 / 47983, el, len(data) / 4 / el if el else 0))
w = wave.open(out, 'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(48000); w.writeframes(bytes(data)); w.close()
