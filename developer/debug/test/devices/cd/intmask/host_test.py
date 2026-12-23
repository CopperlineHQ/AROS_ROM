#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Exercise the production CD32 interrupt-mask helpers with an injected IRQ."""
import argparse
import pathlib
import re
import shlex
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--cc', default='cc')
parser.add_argument('--source', type=pathlib.Path)
parser.add_argument('--expect-failure', action='store_true')
parser.add_argument('--require-sanitizers', action='store_true',
                    help='fail when the host compiler cannot build with ASan/UBSan')
args = parser.parse_args()
here = pathlib.Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(here.parents[2]))
from host_sanitizers import sanitizer_options
source = args.source or here.parents[5] / 'arch/m68k-amiga/devs/cd/cd32.c'
text = source.read_text()
start = text.index('static VOID CD32_IntEnable(')
end = text.index('static AROS_INTH1(', start)
rx_start = text.index('static VOID CD32_ArmAsyncResponse(')
rx_end = text.index('/* Command/response timeout', rx_start)
# Exercise the sector wait independently of the rest of the drive protocol.
sector_wait = ''
if 'static UWORD CD32_WaitForSector(' in text:
    a = text.index('static UWORD CD32_WaitForSector(')
    b = text.index('\n}', a) + 2
    sector_wait = '#define TEST_SECTOR_WAIT 1\n' + '\n'.join(
        re.findall(r'^#define CD32_(?:DATA_SLOTS|PBX_MASK|CMD_TIMEOUT_MS) .*', text, re.M)
    ) + '\n' + text[a:b]
elif not args.source:
    raise SystemExit('Missing production sector wait helper')
with tempfile.TemporaryDirectory(prefix='aros-cd32-intmask-') as directory:
    unit = pathlib.Path(directory) / 'test.c'
    binary = pathlib.Path(directory) / 'test'
    unit.write_text('#include "host_support.h"\n' + text[start:end] + text[rx_start:rx_end] + sector_wait +
                    '\n#include "intmask.c"\n')
    compiler = shlex.split(args.cc)
    sanitizers = sanitizer_options(compiler, args.require_sanitizers)
    subprocess.run(compiler + ['-std=c11', '-O1', '-g'] + sanitizers + [
                   '-I', str(here), '-I', str(source.parent), str(unit),
                   '-o', str(binary)], check=True)
    result = subprocess.run([str(binary)])
    expected = 20 if args.expect_failure else 0
    if result.returncode != expected:
        raise SystemExit(f'Expected exit {expected}, got {result.returncode}')

    if 'static UWORD CD32_WaitForSector(' in text:
        def function(signature):
            pos = text.index(signature)
            return text[pos:text.index('\n}', pos) + 2]
        (unit.parent / 'readloop.h').write_text(
            function('static int CD32_FirstSectorSlot(') + '\n' +
            function('static LONG CD32_CmdRead(') + '\n')
        unit.write_text('\n'.join(re.findall(
            r'^#define CD32_(?:DATA_SLOTS|PBX_MASK) .*', text, re.M)) +
            '\n#include "reuse.c"\n')
        subprocess.run(compiler + ['-std=c11', '-O1', '-g'] + sanitizers + [
            '-I', str(here), '-I', directory, str(unit), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
