"""Translate two guest addresses using physical reads from the Bochs debugger."""
import json
import re
import time


def probe_addresses(process, output, serial, check_kernel_stack=False):
    results = []
    with (output / 'bochs-console.log').open('rb') as console:
        pending = b''

        def prompt():
            nonlocal pending
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline:
                pending += console.read()
                match = re.search(rb'<bochs:\d+> ', pending)
                if match:
                    reply = pending[:match.start()].decode(errors='replace')
                    pending = pending[match.end():]
                    return reply
                if process.poll() is not None:
                    break
                if serial.exists() and 'SHM_FAILED' in serial.read_text(errors='replace'):
                    raise RuntimeError('Guest failed before the address probe; see serial.log')
                time.sleep(.05)
            raise RuntimeError('Bochs debugger prompt missing: ' + repr(pending[-1200:]))

        def send(command):
            process.stdin.write((command + '\n').encode('ascii'))
            process.stdin.flush()

        def command(text):
            send(text)
            return prompt()

        def number(pattern, text):
            found = re.search(pattern, text, re.I | re.M)
            if not found:
                raise ValueError(f'Cannot read {pattern} in {text!r}')
            return int(found[1], 16)

        def word(address):
            reply = command(f'xp /1wx 0x{address:x}')
            return number(r':\s*(0x[0-9a-f]+)\s*$', reply)

        def segment_base(low, high):
            return ((low >> 16) | ((high & 0xff) << 16) | (high & 0xff000000))

        prompt()
        send('c')
        for index in range(2):
            prompt()
            seen = re.findall(r'^MAP_PROBE pid=(\d+) logical=(0x[0-9a-f]+)$',
                              serial.read_text(), re.M)
            assert len(seen) == index + 1, seen
            pid, logical = int(seen[index][0]), int(seen[index][1], 16)
            state = command('sreg')
            regs = command('creg')
            ds = number(r'^ds:\s*(?:s=)?(0x[0-9a-f]+)', state)
            cs = number(r'^cs:\s*(?:s=)?(0x[0-9a-f]+)', state)
            ldtr = number(r'^ldtr:\s*(?:s=)?(0x[0-9a-f]+)', state)
            gdtr = number(r'^gdtr:base=(0x[0-9a-f]+)', state)
            cr3 = number(r'\bCR3\s*=\s*(0x[0-9a-f]+)', regs)
            assert cs & 3 == ds & 3 == 3 and ds & 4 and not ldtr & 4
            ldt_descriptor = gdtr + (ldtr >> 3) * 8
            # Linux 0.11 identity maps kernel and descriptor table memory.
            ldt_words = [word(ldt_descriptor), word(ldt_descriptor + 4)]
            ldt = segment_base(*ldt_words)
            stack_context = {}
            if check_kernel_stack:
                tr = number(r'^tr:\s*(?:s=)?(0x[0-9a-f]+)', state)
                assert tr == 0x20 and ldtr > 0x28, (tr, ldtr)
                descriptor = gdtr + (tr >> 3) * 8
                tss = segment_base(word(descriptor), word(descriptor + 4))
                esp0, ss0 = word(tss + 4), word(tss + 8) & 0xffff
                assert esp0 == (ldt & ~4095) + 4096 and ss0 == 0x10, (tss, ldt, esp0, ss0)
                stack_context = dict(tr=tr, shared_tss=tss, kernel_esp0=esp0, kernel_ss0=ss0)
            descriptor = ldt + (ds >> 3) * 8
            data_words = [word(descriptor), word(descriptor + 4)]
            data_base = segment_base(*data_words)
            linear = data_base + logical
            directory_entry = (cr3 & 0xfffff000) + (linear >> 22) * 4
            pde = word(directory_entry)
            assert pde & 1 and not pde & 128
            table_entry = (pde & 0xfffff000) + ((linear >> 12) & 1023) * 4
            pte = word(table_entry)
            assert pte & 1
            physical = (pte & 0xfffff000) | (linear & 4095)
            initial = word(physical)
            assert initial == 0x12345678
            command(f'setpmem 0x{physical:x} 4 0')
            assert word(physical) == 0
            results.append(dict(pid=pid, cs=cs, ds=ds, ldtr=ldtr, gdtr=gdtr, cr3=cr3,
                                ldt_descriptor=ldt_descriptor, ldt_words=ldt_words, ldt=ldt,
                                data_descriptor=descriptor, data_words=data_words, data_base=data_base,
                                logical=logical, linear=linear, directory_entry=directory_entry,
                                pde=pde, table_entry=table_entry, pte=pte, physical=physical,
                                initial_value=initial, written_value=0, **stack_context))
            (output / 'address-probes.json').write_text(json.dumps(results, indent=2) + '\n')
            send('c')
