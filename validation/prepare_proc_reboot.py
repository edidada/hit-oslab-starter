"""Verify the warm disk and copy it byte for byte under a new Bochs path."""

import hashlib
import json
import re
from pathlib import Path

from minix_image import MinixImage


output = Path(__file__).resolve().parent / 'output'
first_serial = (output / 'first-boot/serial.log').read_text()
guest_nodes = {name: int(number) for name, number in
               re.findall(r'^PROC_NODE (/proc/\w+) inode=(\d+)$', first_serial, re.M)}
paths = ('/proc/psinfo', '/proc/hdinfo', '/proc/inodeinfo')
if guest_nodes.keys() != set(paths):
    raise ValueError('First boot did not log all three proc nodes')

source = output / 'hdc.img'
disk = MinixImage(source)
for node_id, path in enumerate(paths):
    inode_number = disk.lookup(path)
    inode = disk.inode(inode_number)
    if inode_number != guest_nodes[path] or inode[0] != 0o30444 or inode[6] != node_id:
        raise ValueError(f'First-boot inode is not persisted on disk: {path}')

# Bochs may leave a lock beside its image when the old debugger process exits.
# A new pathname starts the next guest with exactly the first guest's disk bytes.
data = source.read_bytes()
destination = output / 'hdc-reboot.img'
destination.write_bytes(data)
digest = hashlib.sha256(data).hexdigest()
if hashlib.sha256(destination.read_bytes()).hexdigest() != digest:
    raise ValueError('Reboot copy differs from the first boot disk')
evidence = {'image_bytes': len(data), 'image_sha256': digest, 'persisted_proc_nodes': guest_nodes}
(output / 'reboot-image.json').write_text(json.dumps(evidence, indent=2) + '\n')
print(json.dumps(evidence))
