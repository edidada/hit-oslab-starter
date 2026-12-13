"""Prepare a disposable copy of the original course disk; no guest execution."""
import hashlib
import json
import sys
import tarfile
from pathlib import Path
from minix_image import MinixImage

root = Path(__file__).resolve().parents[1]
out = root / 'validation/output'
out.mkdir(exist_ok=True)
disk = out / 'hdc.img'
with tarfile.open(root / 'common/bochs-and-hdc.tar.gz') as archive:
    disk.write_bytes(archive.extractfile('hdc-0.11.img').read())
    for name in ['BIOS-bochs-latest', 'vgabios.bin']:
        (out / name).write_bytes(archive.extractfile('bochs/' + name).read())
image = MinixImage(disk)
manifest = []
def put(path, data):
    image.put(path, data)
    manifest.append({'path': path, 'sha256': hashlib.sha256(data).hexdigest(),
                     'bytes': len(data)})

trace = sys.argv[1:] == ['--trace']
for name in ['testlab2.c', 'testlab2.sh']:
    put('/usr/root/' + name, (root / 'common/files' / name).read_bytes())
for name in ['iam.c', 'whoami.c', 'boundary.c', 'runlab.sh']:
    put('/usr/root/' + name, (root / 'labs/syscalls' / name).read_bytes())
header = image.read(image.lookup('/usr/include/unistd.h'))
if b'__NR_iam' in header or b'__NR_whoami' in header:
    raise ValueError('Original disk already defines the new calls')
put('/usr/include/unistd.h',
    b'#define __NR_iam 72\n#define __NR_whoami 73\n' + header)
rc = image.read(image.lookup('/etc/rc'))
# Linux 0.11 has console=4:0, COM1=4:1, COM2=4:2 (not modern 4:64).
serial_inode = image.inode(image.lookup('/dev/tty1'))
if serial_inode[0] & 0xf000 != 0x2000 or serial_inode[6] != 0x401:
    raise ValueError('Original /dev/tty1 is not Linux 0.11 COM1')
put('/etc/rc', rc + b'\n/bin/sh /usr/root/runlab.sh > /dev/tty1 2>&1\n')
if trace:
    for name in ['process.c', 'runtrace.sh']:
        put('/usr/root/' + name, (root / 'labs/process-trace' / name).read_bytes())
    put('/etc/rc', image.read(image.lookup('/etc/rc')) +
        b'/bin/sh /usr/root/runtrace.sh > /dev/tty1 2>&1\n')
image.save()
floppy = (root / 'linux-0.11/Image').read_bytes()
if floppy[510:512] != b'\x55\xaa' or len(floppy) > 1474560:
    raise ValueError('Invalid boot image')
(out / 'floppy.img').write_bytes(floppy.ljust(1474560, b'\0'))
(out / 'injection.json').write_text(json.dumps(manifest, indent=2) + '\n')
print('Original grader payloads read back byte-for-byte; original disk preserved')
