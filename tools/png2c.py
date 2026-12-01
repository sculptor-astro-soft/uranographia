#!/usr/bin/env python3
"""A PNG as a C array, to compile the splash medallion into a program: png2c.py in.png out.h"""
import sys
data = open(sys.argv[1], 'rb').read()
with open(sys.argv[2], 'w') as f:
    f.write('/* %s, compiled in by tools/png2c.py (Uranographia); generated, do not edit */\n' % sys.argv[1].split('/')[-1])
    f.write('static const unsigned char splash_png[] = {\n')
    for i in range(0, len(data), 16):
        f.write('    ' + ', '.join('0x%02x' % b for b in data[i:i + 16]) + ',\n')
    f.write('};\n')
