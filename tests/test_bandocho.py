#!/usr/bin/env python3
"""Đối chiếu bộ đọc lệnh nhớ với Capstone trên lệnh ngẫu nhiên. Cần: python3 -m pip install capstone"""
import os, random, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
from bandocho import access
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM, CS_AC_READ
from capstone.arm64 import *

def main(n=250000, seed=1):
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM); md.detail = True; r = random.Random(seed); M = (1 << 64) - 1
    num = {ARM64_REG_SP: 31, ARM64_REG_X29: 29, ARM64_REG_X30: 30}
    for i in range(29): num[ARM64_REG_X0 + i] = i; num[ARM64_REG_W0 + i] = i
    num[ARM64_REG_W0 + 29] = 29; num[ARM64_REG_W0 + 30] = 30
    seen, wrong, missed, extra = 0, [], [], []
    tops = [0x38, 0x39, 0x3c, 0x3d, 0x28, 0x29, 0x2c, 0x2d, 0x08, 0x19, 0x18, 0x1c, 0x0c, 0x0d]
    for _ in range(n):
        w = r.getrandbits(32) & ~(0x3f << 24) | r.choice(tops) << 24; pc = r.getrandbits(46) & ~3
        x = [r.getrandbits(64) for _ in range(32)]
        ins = next(md.disasm(w.to_bytes(4, 'little'), pc), None)
        if ins is None: continue
        name = ins.mnemonic
        if name.startswith(('prfm', 'prfum', 'rprfm', 'stg', 'st2g', 'stz', 'ldg', 'irg', 'cpy', 'set', 'ldra', 'ldclrp', 'ldsetp', 'swpp', 'ld64', 'st64', 'gcs', 'ldiapp', 'stilp', 'rcw', 'ldsmin', 'stl1', 'ldap1')): continue
        want = None
        for op in ins.operands:
            if op.type == ARM64_OP_MEM:
                if op.mem.base not in num: break
                a = x[num[op.mem.base]]
                if op.mem.index:
                    ix = op.mem.index
                    if ix in (ARM64_REG_XZR, ARM64_REG_WZR): o = 0
                    elif ix in num: o = x[num[ix]]
                    else: break
                    if op.ext == ARM64_EXT_UXTW: o &= 0xffffffff
                    if op.ext == ARM64_EXT_SXTW: o &= 0xffffffff; o -= (o >> 31) << 32
                    a += o << (op.shift.value if op.shift.type else 0)
                post = ins.op_str.rstrip().split(']')[-1].strip().startswith(',')
                want = (a + (0 if post else op.mem.disp)) & M
        if name in ('ldr', 'ldrsw') and want is None and len(ins.operands) == 2 and ins.operands[1].type == ARM64_OP_IMM: want = ins.operands[1].imm & M
        got = access(w, pc, x)
        if want is None: continue
        seen += 1
        if got is None: missed.append(ins.mnemonic + ' ' + ins.op_str)
        elif got[0] != want: wrong.append('%08x %s %s' % (w, ins.mnemonic, ins.op_str))
    print('%d lệnh nhớ đối chiếu, %d địa chỉ sai, %d lệnh bỏ sót' % (seen, len(wrong), len(missed)))
    print('  sai:', wrong[:6]); print('  sót:', sorted({m.split()[0] for m in missed})[:20])
    return bool(wrong) or len(missed) > seen * .02

if __name__ == '__main__': sys.exit(main())
