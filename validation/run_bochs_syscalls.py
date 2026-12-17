"""Run the original HITOS Bochs hardware configuration on Actions."""
import hashlib
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

root = Path(__file__).resolve().parents[1]
out = root / 'validation/output'
serial = out / 'serial.log'
trace = '--trace' in sys.argv[1:]
semaphore = '--semaphore' in sys.argv[1:]
shared_memory = '--shm' in sys.argv[1:]
terminal = '--terminal' in sys.argv[1:]
proc = '--proc' in sys.argv[1:]
kernel_stack = '--kernel-stack' in sys.argv[1:]
swap = '--swap' in sys.argv[1:]
disk_name = 'hdc-reboot.img' if '--proc-reboot' in sys.argv[1:] else 'hdc.img'
end_marker = 'PROCESS_TRACE_END' if trace else 'GUEST_GRADERS_END'
if semaphore:
    end_marker = 'SEMAPHORE_END'
if shared_memory:
    end_marker = 'SHM_END'
if terminal:
    end_marker = 'TERM_END'
if proc:
    end_marker = 'PROC_END'
if kernel_stack:
    end_marker = 'SWITCH_END'
if swap:
    end_marker = 'SWAP_END'
megs = 4 if swap else 16
slave_line = (
    f'ata0-slave: type=disk, path="{out / "swap.img"}", mode=flat, cylinders=16, heads=16, spt=32\n'
    if swap else ''
)
config = f'''megs: {megs}
romimage: file={out / 'BIOS-bochs-latest'}
vgaromimage: file={out / 'vgabios.bin'}
floppya: 1_44="{out / 'floppy.img'}", status=inserted
ata0: enabled=1, ioaddr1=0x1f0, ioaddr2=0x3f0, irq=14
ata0-master: type=disk, path="{out / disk_name}", mode=flat, cylinders=204, heads=16, spt=38
{slave_line}boot: a
log: {out / 'bochs.log'}
panic: action=fatal
error: action=report
info: action=report
debug: action=ignore
display_library: x
cpu: count=1, ips=4000000, reset_on_triple_fault=0
clock: sync=none, time0=local
mouse: enabled=0
com1: enabled=1, mode=file, dev={serial}
'''
if shared_memory or terminal:
    config += 'magic_break: enabled=1\n'
(out / 'bochsrc.txt').write_text(config)
if serial.exists():
    serial.unlink()
for lock_file in out.glob('*.lock'):
    lock_file.unlink()
env = dict(os.environ, DISPLAY=':99')
started = time.monotonic()
with (out / 'xvfb.log').open('w') as xlog, (out / 'bochs-console.log').open('w') as log:
    xserver = subprocess.Popen(['Xvfb', ':99', '-screen', '0', '800x600x24'],
                               stdout=xlog, stderr=subprocess.STDOUT)
    process = None
    try:
        time.sleep(2)
        process = subprocess.Popen(['bochs', '-q', '-f', str(out / 'bochsrc.txt')],
                                   stdout=log, stderr=subprocess.STDOUT,
                                   stdin=subprocess.PIPE, env=env)
        if shared_memory:
            from bochs_address_probe import probe_addresses
            probe_addresses(process, out, serial, check_kernel_stack=kernel_stack)
        elif terminal:
            from bochs_terminal_probe import verify_terminal
            verify_terminal(process, out, serial, env)
        else:
            process.stdin.write(b'c\n')
            process.stdin.flush()
        while time.monotonic() - started < 300:
            text = serial.read_text(errors='replace') if serial.exists() else ''
            if (end_marker in text or process.poll() is not None
                    or (semaphore and 'SEMAPHORE_FAILED' in text)
                    or (shared_memory and 'SHM_FAILED' in text)
                    or (proc and 'PROC_FAILED' in text)
                    or (kernel_stack and 'SWITCH_FAILED' in text)
                    or (swap and 'SWAP_FAILED' in text)):
                break
            time.sleep(1)
    finally:
        if process is not None:
            try:
                subprocess.run(['ffmpeg', '-y', '-f', 'x11grab', '-video_size', '800x600',
                                '-i', ':99', '-frames:v', '1', str(out / 'bochs-screen.png')],
                               stdout=log, stderr=subprocess.STDOUT, timeout=20)
            except subprocess.TimeoutExpired:
                log.write('Timed out capturing the guest screen\n')
        for child in [process, xserver]:
            if child is not None and child.poll() is None:
                child.terminate()
                try:
                    child.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait()
text = serial.read_text(errors='replace') if serial.exists() else ''
print(text)
checks = {
    'original_c_grader_50': 'Final result: 50%' in text,
    'original_shell_grader_30': 'Score: 10+10+10 = 30%' in text,
    'boundary_checks': 'BOUNDARY_PASS' in text and 'BOUNDARY_FAIL' not in text,
    'guest_finished': 'GUEST_GRADERS_END' in text,
    'original_c_eight_cases': len(re.findall(r'^Test case [1-8]:.*PASS$', text, re.M)) == 8,
}
if trace:
    checks['guest_trace_finished'] = 'PROCESS_TRACE_END' in text
if semaphore:
    checks['guest_semaphore_finished'] = 'SEMAPHORE_END' in text
if shared_memory:
    checks['guest_shared_memory_finished'] = 'SHM_END' in text
if terminal:
    checks['guest_terminal_finished'] = 'TERM_END' in text
if proc:
    checks['guest_proc_finished'] = 'PROC_END' in text and 'PROC_FAILED' not in text
    for marker in ('PROC_NODES_OK', 'PROC_OFFSETS_OK', 'PROC_LIVE_OK', 'PROC_BITMAPS_OK'):
        checks[marker.lower()] = marker in text
if kernel_stack:
    checks['guest_kernel_stack_finished'] = 'SWITCH_END' in text and 'SWITCH_FAILED' not in text
    checks['single_task_register'] = 'SWITCH_REGISTERS_END tr=0020,0020' in text
    checks['fork_and_x87_preserved'] = 'SWITCH_X87_END parent=12345 child=54321' in text
    checks['blocking_round_trips_and_cow'] = 'SWITCH_PIPES_END turns=64 private=17' in text
if swap:
    checks['guest_swap_finished'] = 'SWAP_END' in text and 'SWAP_FAILED' not in text
    checks['swap_integrity_ok'] = 'SWAP_INTEGRITY_OK pages=820' in text
    checks['swap_fork_cow_ok'] = 'SWAP_FORK_COW_OK' in text
    checks['swap_write_failure_recovered'] = 'SWAP_WRITE_FAIL_OK' in text
    checks['swap_read_failure_recovered'] = 'SWAP_READ_FAIL_OK' in text
result = {'checks': checks, 'emulator': 'Bochs',
          'geometry': {'cylinders': 204, 'heads': 16, 'sectors': 38},
          'elapsed_seconds': time.monotonic() - started,
          'source_sha': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root,
                                                text=True).strip(),
          'kernel_image_sha256': hashlib.sha256((root / 'linux-0.11/Image').read_bytes()).hexdigest()}
(out / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
if not all(checks.values()):
    raise SystemExit('Bochs guest acceptance failed; inspect serial and emulator logs/screenshot')
