"""Verify keyboard scan-code handling and VGA output in the original Bochs guest."""

import hashlib
import json
import re
import subprocess
import time


def verify_terminal(process, output, serial, env):
    with (output / 'bochs-console.log').open('rb') as console:
        pending = b''

        def poll(predicate, description):
            deadline = time.monotonic() + 75
            while time.monotonic() < deadline:
                if process.poll() is not None:
                    raise RuntimeError(f'Bochs exited while waiting for {description}')
                marker = predicate()
                if marker:
                    return marker
                time.sleep(0.05)
            raise RuntimeError(f'Timed out waiting for {description}')

        def prompt():
            nonlocal pending
            pending += console.read()
            match = re.search(rb'<bochs:\d+> ', pending)
            if match:
                pending = pending[match.end():]
            return match

        def send(command):
            process.stdin.write((command + '\n').encode('ascii'))
            process.stdin.flush()

        def serial_has(text):
            if not serial.exists():
                return False
            seen = serial.read_text(errors='replace')
            if 'TERM_FAILED' in seen or 'TERM_KEYBOARD_FAILED' in seen:
                raise RuntimeError('Terminal fixture reported failure; see serial.log')
            return text in seen

        def find_window():
            status = subprocess.run(['xdotool', 'search', '--onlyvisible', '--name', '^Bochs'],
                                    env=env, capture_output=True, text=True, timeout=8)
            matches = status.stdout.splitlines()
            return matches[0] if matches else None

        def keys(window, *arguments):
            subprocess.run(['xdotool', 'windowfocus', '--sync', window, *arguments],
                           env=env, check=True, timeout=10)

        poll(prompt, 'initial debugger prompt')
        send('c')
        window = poll(find_window, 'Bochs X11 window')
        # One physical hold must not become X11 release/press pairs.
        # The emulated keyboard remains responsible for typematic make codes.
        subprocess.run(['xset', 'r', 'off'], env=env, check=True, timeout=10)
        results = []
        for stage in range(4):
            if stage:
                ready = f'TERM_WAIT {stage}'
                poll(lambda: serial_has(ready), ready)
                if stage == 1:
                    keys(window, 'keydown', 'F12', 'sleep', '0.85', 'keyup', 'F12')
                else:
                    keys(window, 'key', 'F12')
                keys(window, 'key', 'Return')
            marker = f'TERM_STAGE {stage} Ab-Zx!135 FILE_OK'
            poll(lambda: serial_has(marker), marker)
            keys(window, 'key', '--delay', '150', 'x', 'Return')
            poll(prompt, f'VGA capture breakpoint {stage}')
            dump = output / f'terminal-vga-{stage}.bin'
            send(f'writemem "{dump}" 0xb8000 0x8000')
            poll(prompt, f'VGA capture result {stage}')
            vga = dump.read_bytes()
            expected = f'{stage}:' + ('**-**!135' if stage % 2 else 'Ab-Zx!135')
            characters = vga[::2]
            offset = characters.find(expected.encode())
            if offset == -1:
                visible = re.search(rb'%d:[ -~]{9}' % stage, characters)
                actual = visible.group() if visible else None
                raise RuntimeError(f'VGA did not render {expected!r}, matching row segment: {actual!r}')
            display_attributes = vga[1::2][offset:offset + len(expected)]
            if display_attributes != b'\x70' * len(expected):
                raise RuntimeError(f'Console dropped SGR reverse video at stage {stage}')
            echo = chr(characters[offset + 80])
            if echo != ('*' if stage % 2 else 'x'):
                raise RuntimeError(f'Wrong keyboard echo at stage {stage}: {echo!r}')
            screen = output / f'terminal-screen-{stage}.png'
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'x11grab', '-video_size', '800x600',
                            '-i', env['DISPLAY'], '-frames:v', '1', str(screen)],
                           check=True, timeout=20)
            results.append({'stage': stage, 'text': expected, 'display_attribute': '0x70', 'echo': echo,
                            'vga_offset': 2 * offset, 'vga_sha256': hashlib.sha256(vga).hexdigest()})
            send('c')
        poll(lambda: serial_has('TERM_END'), 'terminal fixture completion')
        # The UART can still hold queued bytes when a magic breakpoint stops the VM.
        for stage in range(4):
            if not serial_has(f'TERM_KEYBOARD_OK {stage}'):
                raise RuntimeError(f'Unchanged keyboard input was not observed at stage {stage}')
    evidence = {'emulator': 'Bochs', 'screens': results, 'file_and_serial_preserved': True,
                'keyboard_input_preserved': True}
    (output / 'terminal-result.json').write_text(json.dumps(evidence, indent=2) + '\n')
    print(json.dumps(evidence, indent=2))
