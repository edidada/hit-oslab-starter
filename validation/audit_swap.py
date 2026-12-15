"""Audit Linux 0.11 swap partition & Clock page replacement metrics from Bochs serial log."""
import json
import re
from pathlib import Path

root = Path(__file__).resolve().parents[1]
out = root / 'validation/output'
text = (out / 'serial.log').read_text(errors='replace')


def parse_block(tag: str) -> dict:
    m = re.search(rf'SWAPINFO_BEGIN {tag}\r?\n(.*?)SWAPINFO_END {tag}', text, re.S)
    if not m:
        raise SystemExit(f'Missing SWAPINFO block: {tag}')
    kv = {}
    for line in m.group(1).splitlines():
        if ':' in line:
            k, v = line.split(':', 1)
            kv[k.strip()] = int(v.strip())
    return kv


before = parse_block('before')
after_fill = parse_block('after_fill')
after_verify = parse_block('after_verify')
after_exit = parse_block('after_exit')

reclaimed_swap_slots = after_verify.get('swap_used_pages', 0) - after_exit.get('swap_used_pages', 0)

checks = {
    'swap_active': before.get('swap_active') == 1,
    'swap_total_pages_1019': before.get('swap_total_pages') == 1019,
    'swap_used_zero_before': before.get('swap_used_pages') == 0,
    'swap_out_happened_on_fill': after_fill.get('swap_out', 0) >= 50,
    'swap_used_nonzero_on_fill': after_fill.get('swap_used_pages', 0) >= 50,
    'clock_second_chances_exercised': after_fill.get('clock_second_chances', 0) > 0,
    'swap_in_happened_on_verify': after_verify.get('swap_in', 0) >= 50,
    'swap_slots_reclaimed_after_exit': reclaimed_swap_slots >= 100 and after_exit.get('free_pages', 0) >= 600,
    'integrity_marker': 'SWAP_INTEGRITY_OK pages=820' in text,
    'fork_cow_marker': 'SWAP_FORK_COW_OK' in text,
    'no_swap_failure': 'SWAP_FAILED' not in text,
}

audit = {
    'checks': checks,
    'reclaimed_swap_slots': reclaimed_swap_slots,
    'note': 'Surviving init/sh processes legitimately retain a small number of cold swapped pages after swaptest exits.',
    'snapshots': {
        'before': before,
        'after_fill': after_fill,
        'after_verify': after_verify,
        'after_exit': after_exit,
    },
}
(out / 'swap-audit.json').write_text(json.dumps(audit, indent=2) + '\n')
print(json.dumps(audit, indent=2))
if not all(checks.values()):
    raise SystemExit('HITOS swap audit failed')
