"""Run the real 0.11 image in QEMU on Actions and inspect guest output."""
import hashlib
import json
import re
import socket
import subprocess
import time
from pathlib import Path

root = Path(__file__).resolve().parents[1]
out = root / 'validation/output'
serial = out / 'serial.log'
monitor = str(out / 'monitor.sock')
command = ['qemu-system-i386', '-machine', 'pc,accel=tcg', '-cpu', '486',
           '-m', '16', '-boot', 'a', '-no-reboot', '-display', 'none',
           '-drive', f'file={out / "floppy.img"},format=raw,if=floppy',
           '-drive', f'file={out / "hdc.img"},format=raw,if=ide,index=0',
           '-serial', f'file:{serial}', '-monitor', f'unix:{monitor},server=on,wait=off']
(out / 'qemu-command.json').write_text(json.dumps(command, indent=2))
started = time.monotonic()
with (out / 'qemu.log').open('w') as log:
    process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
    try:
        text = ''
        while time.monotonic() - started < 240:
            text = serial.read_text(errors='replace') if serial.exists() else ''
            if 'GUEST_GRADERS_END' in text or process.poll() is not None:
                break
            time.sleep(1)
        try:
            with socket.socket(socket.AF_UNIX) as connection:
                connection.settimeout(5)
                connection.connect(monitor)
                connection.recv(4096)
                connection.sendall(f'pmemsave 0xb8000 4000 {out / "vga.bin"}\n'.encode())
                time.sleep(1)
                connection.recv(8192)
                connection.sendall(f'screendump {out / "screen.ppm"}\n'.encode())
                time.sleep(1)
                connection.recv(8192)
        except OSError as error:
            (out / 'monitor-error.txt').write_text(str(error))
    finally:
        process.terminate()
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
vga = out / 'vga.bin'
if vga.exists():
    raw = vga.read_bytes()[::2]
    (out / 'vga.txt').write_text('\n'.join(raw[i:i + 80].decode('cp437')
                               for i in range(0, len(raw), 80)))
text = serial.read_text(errors='replace') if serial.exists() else ''
print(text)
checks = {
    'original_c_grader_50': 'Final result: 50%' in text,
    'original_shell_grader_30': 'Score: 10+10+10 = 30%' in text,
    'boundary_checks': 'BOUNDARY_PASS' in text and 'BOUNDARY_FAIL' not in text,
    'guest_finished': 'GUEST_GRADERS_END' in text,
    'original_c_eight_cases': len(re.findall(r'^Test case [1-8]:.*PASS$', text, re.M)) == 8,
}
result = {'checks': checks, 'elapsed_seconds': time.monotonic() - started,
          'source_sha': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root,
                                                text=True).strip(),
          'kernel_image_sha256': hashlib.sha256((root / 'linux-0.11/Image').read_bytes()).hexdigest()}
(out / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
if not all(checks.values()):
    raise SystemExit('Guest acceptance failed; inspect serial.log, vga.txt and qemu.log')
