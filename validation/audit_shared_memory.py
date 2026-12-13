"""Verify physical address probes and both complete shared-memory streams."""
import hashlib
import json
from pathlib import Path
import re
import subprocess

root = Path(__file__).resolve().parents[1]
out = root / 'validation/output'


def verify_stream(text):
    producer = re.findall(r'^PRODUCER pid=(\d+) key=(\d+) id=(\d+)$', text, re.M)
    consumer = re.findall(r'^CONSUMER pid=(\d+) key=(\d+) id=(\d+)$', text, re.M)
    assert len(producer) == len(consumer) == 1, (producer, consumer)
    assert producer[0][0] != consumer[0][0] and producer[0][1:] == consumer[0][1:]
    rows = re.findall(r'^(\d+): (\d+)$', text, re.M)
    assert all(pid == consumer[0][0] for pid, _ in rows)
    assert [int(item) for _, item in rows] == list(range(501))
    peak = re.findall(r'^PRODUCER_END peak=(\d+) count=0$', text, re.M)
    assert len(peak) == 1 and 0 < int(peak[0]) <= 10
    assert re.findall(r'^CONSUMER_END$', text, re.M) == ['CONSUMER_END']
    return dict(producer_pid=int(producer[0][0]), consumer_pid=int(consumer[0][0]),
                key=int(producer[0][1]), segment_id=int(producer[0][2]),
                consumed=len(rows), peak_items=int(peak[0]), remaining_items=0)


guest = (out / 'serial.log').read_text()
assert 'SHM_API_AND_FORK_PASS' in guest and 'SHM_END' in guest
shared_run = guest.split('SHM_PC_BEGIN\n', 1)[1].split('SHM_PC_END\n', 1)[0]
assert '\nMAP_EXIT value=0\n' in guest
markers = re.findall(r'^MAP_(?:PROBE pid=\d+ logical=0x[0-9a-f]+|EXIT value=0)$', guest, re.M)
assert len(markers) == 4 and all(line.startswith('MAP_PROBE') if i % 2 == 0
                                 else line == 'MAP_EXIT value=0' for i, line in enumerate(markers))
probes = json.loads((out / 'address-probes.json').read_text())
assert len(probes) == 2 and probes[0]['pid'] != probes[1]['pid']
assert probes[0]['logical'] == probes[1]['logical']
for hit in probes:
    assert hit['linear'] == hit['data_base'] + hit['logical']
    assert hit['physical'] == (hit['pte'] & 0xfffff000) + (hit['linear'] & 4095)
    assert hit['initial_value'] == 0x12345678 and hit['written_value'] == 0
source = root / 'labs/shared-memory'
result = dict(source_sha=subprocess.check_output(['git', 'rev-parse', 'HEAD'],
                                                  cwd=root, text=True).strip(),
              file_hashes={name: hashlib.sha256((source / name).read_bytes()).hexdigest()
                           for name in ('producer.c', 'consumer.c', 'maptest.c', 'channel.h')},
              ubuntu_sysv=verify_stream((out / 'shm-host-producer.log').read_text()
                                        + (out / 'shm-host-consumer.log').read_text()),
              linux_011=verify_stream(shared_run), api_and_fork_pass=True,
              bochs_probes=probes)
(out / 'shared-memory-result.json').write_text(json.dumps(result, indent=2) + '\n')
print(json.dumps(result, indent=2))
