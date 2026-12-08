#!/usr/bin/env python3
r"""Put your copy of Recoil in game/, from wherever it is.

    py -3 tools/gamefiles.py E:\                  # the CD in a drive
    py -3 tools/gamefiles.py RECOIL.cue           # a BIN/CUE (the .cue or the .bin)
    py -3 tools/gamefiles.py RECOIL.iso           # a 2048-byte ISO
    py -3 tools/gamefiles.py "C:\Games\Recoil"    # an installed copy (has Recoil.exe)
    py -3 tools/gamefiles.py                      # look in every drive

The disc is an InstallShield 5 installer with its header inside data1.cab;
the movies sit loose in video\. A disc source is unpacked with pcrecomp's
isextract.py, which lays the install out as setup would (Recoil.exe,
mfc42.dll, zbd\, maps\), without running setup or touching the registry, and
video\ is copied beside it. Disc images are read with pcrecomp's ISO9660
walker, so nothing is mounted.

It supplies your own copy to the local build; nothing is downloaded, and none
of it is ever committed.
"""
import os
import shutil
import string
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'game')
STAGE = os.path.join(ROOT, 'work', 'disc')
TOOLS = os.path.join(os.environ.get('PCRECOMP', os.path.join(ROOT, '..', 'pcrecomp')), 'tools', 'assets')
NEEDED = ('Recoil.exe', 'mfc42.dll', 'MSVCP50.DLL', 'Ir50_32.dll', 'zbd/image.zbd', 'zbd/m1/gamez.zbd',
          'video/intro_01.avi')


def complete(d):
    return all(os.path.isfile(os.path.join(d, *n.split('/'))) for n in NEEDED)


def from_disc(d):
    """A folder holding the disc's files (data1.cab, video\\): unpack into game/."""
    cab = os.path.join(d, 'data1.cab')
    print('unpacking the installer in %s' % d)
    subprocess.run([sys.executable, os.path.join(TOOLS, 'isextract.py'), '-o', OUT, cab, cab], check=True)
    v = next((os.path.join(d, n) for n in os.listdir(d) if n.lower() == 'video'), None)
    if v:
        print('copying the movies')
        shutil.copytree(v, os.path.join(OUT, 'video'), dirs_exist_ok=True)


def from_image(path):
    sys.path.insert(0, TOOLS)
    import iso_peek

    if path.lower().endswith('.cue'):   # the first FILE line names the BIN
        with open(path, errors='replace') as f:
            name = next((ln.split('"')[1] for ln in f if ln.strip().upper().startswith('FILE') and '"' in ln), None)
        if not name:
            return False
        path = os.path.join(os.path.dirname(path), name)
    size = os.path.getsize(path)
    raw = size % 2352 == 0 and size % 2048 != 0 or path.lower().endswith('.bin')
    data = 16
    if raw:   # the data track's mode, from its first sector: Mode 2 Form 1 has an 8-byte subheader
        with open(path, 'rb') as f:
            data = 24 if f.read(16)[15] == 2 else 16

    class RawReader(iso_peek.Reader):
        def read(self, off, n):
            out = bytearray()
            while n > 0:
                sec, within = divmod(off, 2048)
                take = min(n, 2048 - within)
                self.fh.seek(sec * 2352 + data + within)
                out += self.fh.read(take)
                off += take
                n -= take
            return bytes(out)

    reader = (RawReader if raw else iso_peek.Reader)(path)
    files = iso_peek.walk(reader)
    if not any(p.lower() == 'data1.cab' for p, _, _ in files):
        return False
    shutil.rmtree(STAGE, ignore_errors=True)
    files = [f for f in files if f[0].lower() == 'data1.cab' or f[0].lower().startswith('video/')]
    print('reading %d files (%d MB) from %s' % (len(files), sum(n for _, _, n in files) >> 20, path))
    for p, off, n in files:
        dst = os.path.join(STAGE, *p.split('/'))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, 'wb') as f:
            for o in range(0, n, 1 << 24):              # 16 MB at a time: the cab is 200 MB
                f.write(reader.read(off + o, min(1 << 24, n - o)))
    from_disc(STAGE)
    return True


def main():
    src = sys.argv[1].strip('"') if len(sys.argv) > 1 else ''
    os.makedirs(os.path.join(ROOT, 'work'), exist_ok=True)
    if not src:
        src = next(('%s:\\' % c for c in string.ascii_uppercase
                    if os.path.isfile('%s:\\data1.cab' % c) and os.path.isfile('%s:\\setup.ins' % c)), '')
        if not src:
            sys.exit('no drive holds the Recoil CD; pass a drive, folder or disc image')
    if os.path.isfile(os.path.join(src, 'data1.cab')):
        from_disc(src)
    elif os.path.isfile(os.path.join(src, 'Recoil.exe')):
        print('copying %s' % src)
        shutil.copytree(src, OUT, dirs_exist_ok=True)
    elif os.path.isfile(src):
        if not from_image(src):
            sys.exit('%s is not a disc image holding Recoil (no data1.cab on it)' % src)
    else:
        sys.exit('%s holds neither the Recoil disc (data1.cab) nor an install (Recoil.exe)' % src)
    if not complete(OUT):
        sys.exit('copied, but %s is still missing a file the game needs (%s)' % (OUT, ', '.join(NEEDED)))
    print('done: %s' % OUT)


if __name__ == '__main__':
    main()
