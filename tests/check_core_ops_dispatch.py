#!/usr/bin/env python3
"""Every rtw88_compat.c helper that touches struct rtw_dev must check g_rtw88_core_ops first.

With another core loaded (RTL8192EE) hw->priv is not an rtw_dev; an unguarded helper would
read and write garbage and drive the chip with rtw88 register code.
"""
import pathlib
import re

src = (pathlib.Path(__file__).parent.parent / 'src/compat/rtw88_compat.c').read_text()
# Only started by rtw88_coex_maintenance_start(), which is guarded.
ALLOWED = {'rtw88_coex_maintenance_worker'}

def unguarded(text):
    bad, seen = [], 0
    for m in re.finditer(r'^(?!static inline|extern)[a-z][^;{}=#]*?\b(\w+)\([^;{}]*\)\s*\n\{(.*?)^\}', text, re.S | re.M):
        name, body = m.groups()
        params = m.group(0).split('{', 1)[0]
        use = re.search(r'struct rtw_(dev|sta_info|vif) \*', body)
        first = use.start() if use else (0 if 'struct rtw_dev' in params else None)
        if first is None:
            continue
        seen += 1
        guard = re.search(r'RTW88_OPS\(|g_rtw88_core_ops', body)
        if name not in ALLOWED and (not guard or (use and guard.start() > first)):
            bad.append(name)
    return bad, seen

bad, seen = unguarded(src)
assert seen >= 20, f'parser found only {seen} helpers'
assert not bad, f'unguarded rtw_dev helpers: {bad}'
broken = re.sub(r'\n    if \(RTW88_OPS\(tx_write\)\)[^\n]*', '', src)
assert unguarded(broken)[0] == ['rtw88_tx_batch_write'], 'self-test: missing guard not detected'
print(f'core ops dispatch OK ({seen} helpers)')
