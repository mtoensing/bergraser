#!/usr/bin/env python3
"""Compare cached diagnostics with pinned upstream, including full tables/collisions."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = root / 'work/rr-decomp'
original = subprocess.check_output(['git', '-C', str(src), 'show', 'HEAD:tools/m0/hw.c'], text=True)
modified = (src / 'tools/m0/hw.c').read_text()
names = ['note', 'hw_addr', 'hw_rcnt', 'hw_wcnt', 'hw_naddr', 'hw_irq_addr', 'hw_irq_cnt', 'hw_irq_n']
def fragment(text, prefix):
    text = text[text.index('#define HWN 256'):text.index('static u32 vblank_counter;')]
    for name in names:
        text = re.sub(r'\b' + name + r'\b', prefix + name, text)
    return text
code = '#include <stdint.h>\n#include <string.h>\n#include <assert.h>\ntypedef uint32_t u32;\nint in_irq_flag;\n'
code += fragment(original, 'old_') + fragment(modified, 'new_')
code += '''
int main(void) {
    uint32_t rng = 42;
    for (unsigned n = 0; n < 1000000; n++) {
        rng = rng * 1664525u + 1013904223u;
        unsigned range = n < 10000 ? 8 : 400;
        u32 p = 0x1f801000u + (rng % range) * 4 + (n % 4);
        if (n % 5 == 0) p = 0x1f801814u;
        in_irq_flag = n % 7 == 0;
        old_note(p, rng >> 31); new_note(p, rng >> 31);
        assert(old_hw_naddr == new_hw_naddr);
        assert(old_hw_irq_n == new_hw_irq_n);
    }
'''
for name in ['hw_addr', 'hw_rcnt', 'hw_wcnt', 'hw_irq_addr', 'hw_irq_cnt']:
    code += f'assert(!memcmp(old_{name}, new_{name}, sizeof(old_{name})));\n'
code += 'return 0; }\n'
with tempfile.TemporaryDirectory(dir=root / 'work') as temp:
    path = Path(temp)
    (path / 'check.c').write_text(code)
    subprocess.run(['cc', '-O2', str(path / 'check.c'), '-o', str(path / 'check')], check=True)
    subprocess.run([str(path / 'check')], check=True)
print('PASS: one million accesses preserve register order, IRQ counts and read/write counts.')
