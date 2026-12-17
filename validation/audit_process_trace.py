"""Validate the guest's persisted trace and report the sample's scheduling data."""
import hashlib
import json
import re
import sys
from pathlib import Path
from minix_image import MinixImage

slice_ticks = int(sys.argv[1])
mode_arg = sys.argv[2] if len(sys.argv) > 2 else 'priority'
modes = {
    'priority': 'linux-0.11-priority',
    'linux-0.11': 'linux-0.11-priority',
    'linux-0.11-priority': 'linux-0.11-priority',
    'rr': 'fixed-slice-round-robin',
    'round-robin': 'fixed-slice-round-robin',
    'fixed-slice-round-robin': 'fixed-slice-round-robin',
}
assert mode_arg in modes, f'unknown scheduler mode: {mode_arg}'
algorithm = modes[mode_arg]

out = Path(__file__).resolve().parent / 'output'
serial = (out / 'serial.log').read_text()
sample, _, content = serial.partition('TRACE_FILE_BEGIN\n')
records, marker, _ = content.partition('TRACE_FILE_END\n')
assert marker and records, 'Missing guest trace file'
image = MinixImage(out / 'hdc.img')
disk_records = image.read(image.lookup('/var/process.log'))
assert disk_records.startswith(records.encode('ascii')), 'Serial trace differs from persisted disk'
(out / 'process.log').write_text(records, encoding='ascii')
(out / 'process-disk.log').write_bytes(disk_records)

parent = int(re.search(r'^PARENT (\d+)$', sample, re.M)[1])
spawned = re.findall(r'^CHILD (\d+) (\d+)$', sample, re.M)
assert [int(i) for i, _ in spawned] == list(range(5))
pids = [int(pid) for _, pid in spawned]
reaped = re.findall(r'^REAPED (\d+) (\d+)$', sample, re.M)
assert len(set(pids)) == 5 and sorted(int(pid) for pid, _ in reaped) == sorted(pids)
assert all(status == '0' for _, status in reaped)

last_tick = -1
events = {}
all_states = set()
allowed = {'N': 'J', 'J': 'R', 'R': 'JWE', 'W': 'J', 'E': ''}
for line in records.splitlines():
    pid, event, tick = line.split('\t')
    pid, tick = int(pid), int(tick)
    assert tick >= last_tick and event in allowed, line
    last_tick = tick
    all_states.add(event)
    history = events.setdefault(pid, [])
    assert event in (allowed[history[-1][0]] if history else 'N'), (pid, history[-3:], line)
    history.append((event, tick))
assert all_states == set(allowed) and parent in events

stats = []
for index, pid in enumerate(pids):
    history = events[pid]
    assert history[0][0] == 'N' and history[-1][0] == 'E'
    durations = dict.fromkeys('NJRW', 0)
    for (state, start), (_, end) in zip(history, history[1:]):
        durations[state] += end - start
    turnaround = history[-1][1] - history[0][1]
    assert 0 < turnaround <= 3000, (pid, turnaround)
    assert durations['R'] > 0 or index == 2, (pid, durations)
    if index >= 2:
        assert durations['W'] > 0, (pid, durations)
    stats.append(dict(pid=pid, index=index, created_tick=history[0][1], exit_tick=history[-1][1],
                      turnaround_ticks=turnaround, ready_ticks=durations['J'],
                      running_ticks=durations['R'], blocked_ticks=durations['W'],
                      dispatches=sum(state == 'R' for state, _ in history)))
assert max(row['created_tick'] for row in stats) < min(row['exit_tick'] for row in stats)
assert events[parent][-1][0] == 'E'
assert events[parent][-1][1] >= max(row['exit_tick'] for row in stats)
span = max(row['exit_tick'] for row in stats) - min(row['created_tick'] for row in stats)
result = dict(algorithm=algorithm, time_slice_ticks=slice_ticks, sample_sha256=hashlib.sha256(
    (out.parent.parent / 'labs/process-trace/process.c').read_bytes()).hexdigest(),
    state_count=len(records.splitlines()), tracked_processes=len(events),
    serialized_trace_matches_disk_prefix=True, children=stats,
    average_wait_ticks=sum(row['ready_ticks'] for row in stats)/len(stats),
    average_turnaround_ticks=sum(row['turnaround_ticks'] for row in stats)/len(stats),
    average_cpu_ticks=sum(row['running_ticks'] for row in stats)/len(stats),
    span_ticks=span,
    total_child_dispatches=sum(row['dispatches'] for row in stats),
    throughput_children_per_second=100*len(stats)/span)
(out / 'trace-statistics.json').write_text(json.dumps(result, indent=2)+'\n')
print(json.dumps(result, indent=2))
