# the two SID icons (6581 warm, 8580 cool): python3 gen.py, then rsvg-convert -w 256 -h 256 NAME.svg -o ../../assets/sidicons/NAME.png
import math, os
HERE = os.path.dirname(os.path.abspath(__file__))
def tile(name, col, body):
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 128 128">
<defs>
<radialGradient id="bg" cx="50%" cy="30%" r="80%"><stop offset="0" stop-color="#1f2742"/><stop offset="1" stop-color="#090c18"/></radialGradient>
<radialGradient id="gl" cx="50%" cy="42%" r="55%"><stop offset="0" stop-color="{col}" stop-opacity=".30"/><stop offset="1" stop-color="{col}" stop-opacity="0"/></radialGradient>
<filter id="g" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="2.4" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter>
</defs>
<rect x="2" y="2" width="124" height="124" rx="28" fill="url(#bg)" stroke="{col}" stroke-opacity=".45" stroke-width="1.6"/>
<rect x="2" y="2" width="124" height="124" rx="28" fill="url(#gl)"/>
<g fill="none" stroke="{col}" stroke-width="3" stroke-linecap="round" stroke-linejoin="round" filter="url(#g)">{body}</g>
<text x="64" y="115" text-anchor="middle" font-family="DejaVu Sans, Helvetica, Arial, sans-serif" font-weight="700" font-size="14" letter-spacing="2" fill="{col}">{name}</text>
</svg>'''
def chip(C, wave):
    x, y, w, h, n = 20, 30, 88, 50, 10
    s = f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="5" fill="{C}" fill-opacity=".10"/>'
    for i in range(n):
        px = x + 8 + i * (w - 16) / (n - 1)
        s += f'<path d="M{px:.1f} {y-8} V{y} M{px:.1f} {y+h} V{y+h+8}" stroke-width="3"/>'
    s += f'<path d="M{x} {y+h/2-7} a7 7 0 0 1 0 14" stroke-width="2.4" stroke-opacity=".7"/>'    # the notch
    return s + wave
C6 = '#FF9E47'; C8 = '#59D1FF'
# 6581: warm, a sawtooth with a little analogue ripple; 8580: clean, a smooth triangle into a sine
saw = 'M34 66 L46 40 L46 66 L58 40 L58 66 L70 40 L70 66 L82 40 L82 66 L94 40'
tri = 'M34 66 L44 42 L54 66 L64 42 L74 66 L84 42 L94 66'
B = {'6581': (C6, chip(C6, f'<path d="{saw}" stroke-width="3"/><path d="M34 70 H94" stroke-opacity=".35" stroke-width="2" stroke-dasharray="1 5"/>')),
     '8580': (C8, chip(C8, f'<path d="{tri}" stroke-width="3"/><path d="M34 70 H94" stroke-opacity=".35" stroke-width="2"/>'))}
for n, (c, b) in B.items():
    open(os.path.join(HERE, f'{n}.svg'), 'w').write(tile(n, c, b))
