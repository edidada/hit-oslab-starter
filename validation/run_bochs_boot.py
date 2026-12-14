"""Boot the lab floppy on two configurations and inspect real BIOS results."""

import hashlib
import json
import os
import re
import struct
import subprocess
import tarfile
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'validation/output'
PROMPT = re.compile(rb'<bochs:\d+> ')


def prepare():
    boot = (OUT / 'bootsect.bin').read_bytes()
    setup = (OUT / 'setup.bin').read_bytes()
    if len(boot) != 512 or boot[-2:] != b'\x55\xaa' or not 0 < len(setup) <= 4 * 512:
        raise ValueError('Invalid lab boot sector or setup length')
    floppy = (boot + setup.ljust(4 * 512, b'\0')).ljust(1474560, b'\0')
    (OUT / 'boot-lab.img').write_bytes(floppy)
    with tarfile.open(ROOT / 'common/bochs-and-hdc.tar.gz') as bundle:
        for name in ('BIOS-bochs-latest', 'vgabios.bin'):
            (OUT / name).write_bytes(bundle.extractfile('bochs/' + name).read())
    return hashlib.sha256(floppy).hexdigest()


def run(memory, env):
    prefix = OUT / f'boot-{memory}mb'
    config = prefix.with_suffix('.bochsrc')
    config.write_text(f'''megs: {memory}
romimage: file={OUT / 'BIOS-bochs-latest'}
vgaromimage: file={OUT / 'vgabios.bin'}
floppya: 1_44="{OUT / 'boot-lab.img'}", status=inserted
boot: a
log: {prefix}.log
panic: action=fatal
error: action=report
info: action=report
debug: action=ignore
display_library: x
cpu: count=1, ips=4000000, reset_on_triple_fault=0
clock: sync=none, time0=local
mouse: enabled=0
magic_break: enabled=1
''')
    with prefix.with_suffix('.console.log').open('w+b') as output:
        process = subprocess.Popen(['bochs', '-q', '-f', str(config)], stdin=subprocess.PIPE,
                                   stdout=output, stderr=subprocess.STDOUT, env=env)
        with prefix.with_suffix('.console.log').open('rb') as reader:
            pending = b''

            def prompt(command=None):
                nonlocal pending
                if command:
                    process.stdin.write((command + '\n').encode())
                    process.stdin.flush()
                deadline = time.monotonic() + 65
                while time.monotonic() < deadline:
                    pending += reader.read()
                    matched = PROMPT.search(pending)
                    if matched:
                        reply = pending[:matched.start()].decode(errors='replace')
                        pending = pending[matched.end():]
                        return reply
                    if process.poll() is not None:
                        break
                    time.sleep(0.05)
                raise RuntimeError(f'{memory} MiB debugger did not stop for {command}; see console log')

            try:
                prompt()
                stopped = prompt('c')
                if 'magic breakpoint' not in stopped.lower() and 'magic break' not in stopped.lower():
                    raise RuntimeError('Setup did not hit its final magic breakpoint')
                segments = prompt('sreg')
                controls = prompt('creg')
                if not re.search(r'^cs:\s*(?:s=)?0x07e0\b', segments, re.M | re.I):
                    raise RuntimeError('Setup did not execute at segment 0x07e0')
                match = re.search(r'\bCR0\s*=\s*(0x[0-9a-f]+)', controls, re.I)
                if not match or int(match[1], 16) & 0x80000001:
                    raise RuntimeError('Setup enabled protected mode or paging')
                vga = prefix.with_suffix('.vga.bin')
                params = prefix.with_suffix('.params.bin')
                prompt(f'writemem "{vga}" 0xb8000 4000')
                prompt(f'writemem "{params}" 0x90000 8')
                subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'x11grab', '-video_size', '800x600',
                                '-i', env['DISPLAY'], '-frames:v', '1', str(prefix.with_suffix('.png'))],
                               timeout=20, check=True)
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()

    cursor, conventional, extended, video = struct.unpack('<4H', params.read_bytes())
    if cursor != 0x0200 or not 600 <= conventional <= 640 or video != 0x5003:
        raise ValueError(f'Unexpected cursor, conventional memory or video results: {cursor}, {conventional}, {video}')
    if extended != (memory - 1) * 1024:
        raise ValueError(f'BIOS returned {extended} KiB extended memory for a {memory} MiB VM')
    characters = vga.read_bytes()[::2].decode('ascii', errors='replace')
    rows = [characters[start:start + 80].strip() for start in range(0, len(characters), 80)]
    expected = [
        'HITOS Lab is booting...',
        'Now we are in SETUP',
        f'Cursor row/column: 0x{cursor:04X}',
        f'Conventional memory KiB: 0x{conventional:04X}',
        f'Extended memory KiB: 0x{extended:04X}',
        f'Video columns/mode: 0x{video:04X}',
        'SETUP halted in real mode',
    ]
    if rows[:len(expected)] != expected:
        raise ValueError(f'Unexpected VGA rows: {rows[:len(expected)]}')
    return {'memory_mib': memory, 'setup_cs': '0x07e0', 'cpu_mode': 'real',
            'parameter_address': '0x90000', 'cursor': cursor, 'conventional_kib': conventional,
            'extended_kib': extended, 'video_columns_mode': video, 'vga_rows': expected}


def main():
    image_sha = prepare()
    env = dict(os.environ, DISPLAY=':99')
    with (OUT / 'boot-xvfb.log').open('w') as log:
        xserver = subprocess.Popen(['Xvfb', ':99', '-screen', '0', '800x600x24'],
                                   stdout=log, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 10
            while not Path('/tmp/.X11-unix/X99').exists():
                if time.monotonic() >= deadline or xserver.poll() is not None:
                    raise RuntimeError('Xvfb display did not start')
                time.sleep(0.05)
            results = [run(memory, env) for memory in (16, 32)]
        finally:
            if xserver.poll() is None:
                xserver.terminate()
                xserver.wait(timeout=10)
    record = {'commit': os.environ['GITHUB_SHA'], 'boot_image_sha256': image_sha, 'runs': results}
    (OUT / 'boot-result.json').write_text(json.dumps(record, indent=2) + '\n')
    print(json.dumps(record, indent=2))


if __name__ == '__main__':
    main()
