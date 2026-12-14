"""Drive the real Linux 0.11 keyboard IRQ and inspect VGA text cells."""

import hashlib
import json
import socket
import subprocess
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'validation/output'
SERIAL = OUT / 'terminal-serial.log'
QMP = OUT / 'terminal.sock'


def wait_for(process, predicate, description, seconds=75):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f'QEMU exited while waiting for {description}')
        if predicate():
            return
        time.sleep(0.05)
    raise RuntimeError(f'Timed out waiting for {description}')


def serial_has(marker):
    if not SERIAL.exists():
        return False
    text = SERIAL.read_text(errors='replace')
    if 'TERM_FAILED' in text or 'TERM_KEYBOARD_FAILED' in text:
        raise RuntimeError('The terminal guest fixture reported a failure')
    return marker in text


def transact(stream, command, **arguments):
    stream.write((json.dumps({'execute': command, 'arguments': arguments}) + '\n').encode())
    stream.flush()
    while line := stream.readline():
        reply = json.loads(line)
        if 'error' in reply:
            raise RuntimeError(f'QMP {command}: {reply["error"]}')
        if 'return' in reply:
            return reply['return']
    raise RuntimeError(f'QMP closed during {command}')


def press(stream, key, hold=60):
    transact(stream, 'send-key', keys=[{'type': 'qcode', 'data': key}], **{'hold-time': hold})
    time.sleep(hold / 1000 + 0.12)


def read_screen(stream, stage):
    dump = OUT / f'terminal-vga-{stage}.bin'
    transact(stream, 'pmemsave', val=0xB8000, size=0x8000, filename=str(dump))
    vga = dump.read_bytes()
    expected = f'{stage}:' + ('**-**!135' if stage % 2 else 'Ab-Zx!135')
    characters = vga[::2]
    offset = characters.find(expected.encode())
    if offset == -1:
        raise RuntimeError(f'VGA did not render {expected!r}')
    attributes = vga[1::2][offset:offset + len(expected)]
    if attributes != b'\x70' * len(expected):
        raise RuntimeError(f'Console dropped the SGR reverse-video sequence at stage {stage}')
    echo = chr(characters[offset + 80])
    if echo != ('*' if stage % 2 else 'x'):
        raise RuntimeError(f'Wrong keyboard echo at stage {stage}: {echo!r}')
    screen = OUT / f'terminal-screen-{stage}.ppm'
    transact(stream, 'screendump', filename=str(screen))
    return {'stage': stage, 'text': expected, 'display_attribute': '0x70', 'echo': echo,
            'vga_offset': 2 * offset, 'vga_sha256': hashlib.sha256(vga).hexdigest()}


def main():
    QMP.unlink(missing_ok=True)
    SERIAL.unlink(missing_ok=True)
    command = [
        'qemu-system-i386', '-machine', 'pc', '-m', '16M', '-display', 'none',
        '-no-reboot', '-nic', 'none', '-monitor', 'none', '-boot', 'a',
        '-drive', f'file={OUT / "floppy.img"},format=raw,if=floppy,readonly=on',
        '-drive', f'file={OUT / "hdc.img"},format=raw,if=none,id=hitos-disk',
        '-device', 'ide-hd,bus=ide.0,unit=0,drive=hitos-disk,cyls=204,heads=16,secs=38,bios-chs-trans=none',
        '-serial', f'file:{SERIAL}', '-qmp', f'unix:{QMP},server=on,wait=off',
    ]
    with (OUT / 'terminal-qemu.log').open('w') as log:
        process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
        try:
            wait_for(process, QMP.exists, 'QMP socket', seconds=15)
            with socket.socket(socket.AF_UNIX) as client:
                client.settimeout(20)
                client.connect(str(QMP))
                with client.makefile('rwb') as stream:
                    greeting = json.loads(stream.readline())
                    transact(stream, 'qmp_capabilities')
                    results = []
                    for stage in range(4):
                        marker = f'TERM_STAGE {stage} Ab-Zx!135 FILE_OK'
                        wait_for(process, lambda: serial_has(marker), marker)
                        press(stream, 'x')
                        results.append(read_screen(stream, stage))
                        if stage < 3:
                            # The first held key covers the keyboard's repeat interval.
                            press(stream, 'f12', hold=850 if stage == 0 else 60)
                        press(stream, 'ret')
                    wait_for(process, lambda: serial_has('TERM_END'), 'TERM_END')
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
    text = SERIAL.read_text(errors='replace')
    for stage in range(4):
        if f'TERM_KEYBOARD_OK {stage}' not in text:
            raise RuntimeError(f'Keyboard input changed at stage {stage}')
    source = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip()
    result = {'source_sha': source, 'qemu_version': greeting['QMP']['version'], 'screens': results,
              'file_and_serial_preserved': True, 'keyboard_input_preserved': True,
              'kernel_sha256': hashlib.sha256((ROOT / 'linux-0.11/Image').read_bytes()).hexdigest()}
    (OUT / 'terminal-result.json').write_text(json.dumps(result, indent=2) + '\n')
    print(text)
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
