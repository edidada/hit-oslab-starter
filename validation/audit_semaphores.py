"""Check the whole ordered PC stream and the deliberate unsynchronized run."""
import hashlib
import json
from pathlib import Path
import re
import subprocess

root = Path(__file__).resolve().parents[1]
out = root / 'validation/output'


def verify_pc(text):
    assert re.findall(r'^PC_STATUS (\d+)$', text, re.M) == ['0']
    workers = re.findall(r'^CONSUMER (\d+)$', text, re.M)
    producers = re.findall(r'^PRODUCER (\d+)$', text, re.M)
    assert len(workers) == len(set(workers)) == 4, workers
    assert len(producers) == 1 and producers[0] not in workers, producers
    rows = re.findall(r'^(\d+): (\d+)$', text, re.M)
    assert [int(item) for _, item in rows] == list(range(501)), len(rows)
    assert {pid for pid, _ in rows} <= set(workers)
    assert len({pid for pid, _ in rows}) > 1
    ring = re.findall(r'^RING peak=(\d+) count=(\d+)$', text, re.M)
    assert len(ring) == 1 and 0 < int(ring[0][0]) <= 10 and ring[0][1] == '0', ring
    return {'items_in_order': len(rows), 'producer_pid': int(producers[0]),
            'items_per_consumer': {pid: sum(worker == pid for worker, _ in rows) for pid in workers},
            'peak_items': int(ring[0][0]), 'remaining_items': 0}


def verify_unsynchronized(text):
    assert re.findall(r'^PC_STATUS (\d+)$', text, re.M) == ['1'], text[-1500:]
    modes = re.findall(r'^BUFFER_(?:UNDERFLOW|OVERFLOW)$', text, re.M)
    assert modes, text[-1500:]
    return sorted(set(modes))


guest = (out / 'serial.log').read_text()
assert 'SEMAPHORE_END' in guest and 'SEM_API_PASS' in guest and 'SEM_FIFO_AND_UNLINK_PASS' in guest
assert 'PC_UNSYNC_END' in guest
pc_text = guest.split('PC_BEGIN\n', 1)[1].split('PC_END\n', 1)[0]
unsync_text = guest.split('PC_UNSYNC_BEGIN\n', 1)[1].split('PC_UNSYNC_END\n', 1)[0]
result = {
    'source_sha': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip(),
    'pc_source_sha256': hashlib.sha256((root / 'labs/semaphores/pc.c').read_bytes()).hexdigest(),
    'ubuntu_posix': verify_pc((out / 'pc-host.log').read_text()),
    'linux_011_bochs': verify_pc(pc_text),
    'fifo_one_wake_and_unlink_wakeup': True,
    'guest_api_validation_and_capacity': True,
    'ubuntu_unsynchronized': verify_unsynchronized((out / 'pc-host-unsync.log').read_text()),
    'guest_unsynchronized': verify_unsynchronized(unsync_text),
}
(out / 'semaphore-result.json').write_text(json.dumps(result, indent=2) + '\n')
print(json.dumps(result, indent=2))
