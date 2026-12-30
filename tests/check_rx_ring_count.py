#!/usr/bin/env python3
"""RTL8192EE RX ring: the newest frame must be counted, and an empty ring must be empty."""

from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
patch = (root / 'patches/rtlwifi/0003-rtl8192ee-count-all-received-buffers.patch').read_text()
added = ''.join(l[1:] for l in patch.splitlines(True) if l.startswith('+') and not l.startswith('+++'))
expr = re.search(r'remind_cnt = (.*);', added).group(1)

SIZE = 512
for hw, host, want in ((0, 0, 0), (1, 0, 1), (5, 5, 0), (6, 5, 1), (0, 511, 1), (3, 510, 5), (511, 0, 511)):
    got = eval(expr, {'read_point': hw, 'write_point': host, 'RTL_PCI_MAX_RX_COUNT': SIZE})
    assert got == want, (hw, host, got, want)
print('RX ring count OK')
