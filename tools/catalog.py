#!/usr/bin/env python3
"""Function catalog for Recoil.exe: pcrecomp's rtti.py and disasm32, no IDA.

    py -3 tools/catalog.py            # -> work/functions.json

The entry point seeds recursive descent; prologues and a data scan for code
pointers (vtables, MFC message maps) find the rest, and any RTTI vtable slots
go in as seeds. The catalog is derived from the game binary, so it lives in
work/ and is never committed.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(os.environ.get('PCRECOMP', os.path.join(ROOT, '..', 'pcrecomp')), 'tools')
WORK = os.path.join(ROOT, 'work')
EXE = os.path.join(ROOT, 'game', 'Recoil.exe')

os.makedirs(WORK, exist_ok=True)     # gitignored, so absent in a fresh copy
seeds = os.path.join(WORK, 'seeds.json')
subprocess.run([sys.executable, os.path.join(TOOLS, 'cpp', 'rtti.py'), EXE,
                '-o', os.path.join(WORK, 'rtti.json'), '--seeds', seeds], check=True)
subprocess.run([sys.executable, os.path.join(TOOLS, 'disasm', 'disasm32.py'), EXE,
                '-o', os.path.join(WORK, 'functions.json')]
               + (['--seed-functions', seeds] if os.path.exists(seeds) else []), check=True)
