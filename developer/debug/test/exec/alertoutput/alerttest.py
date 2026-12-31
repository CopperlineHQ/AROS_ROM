#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Compare the Amiga emergency output with rendering the complete report."""
import argparse
from pathlib import Path
import shlex
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--cc', default='cc')
args = parser.parse_args()
here = Path(__file__).resolve().parent
src = here.parents[4]
execdir = src / 'rom/exec'
kernel = src / 'rom/kernel'
amiga = src / 'arch/m68k-amiga/exec'
with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    for name in ('kernel_base.h', 'kernel_debug.h'):
        (root / name).touch()
    code = (execdir / 'alertstrings.c').read_text()
    writer = code[code.index('APTR AlertPutCh('):code.index('STRPTR Alert_GetTitle(')]
    context = (src / 'arch/m68k-all/exec/alert_cpu.c').read_text()
    context = context[context.index('#define SEG_SEM'):context.index('/* Unwind')]
    unit = root / 'test.c'
    unit.write_text('#include "console.h"\n' + writer +
                    '\n#include "registers.h"\n' + context + '\n#include "alertoutput.c"\n')
    binary = root / 'test'
    subprocess.run(shlex.split(args.cc) + [
        '-std=gnu11', '-O1', '-g', '-fsanitize=address,undefined',
        '-fno-sanitize-recover=all', '-I', str(root), '-I', str(here),
        '-I', str(amiga), '-I', str(execdir), '-I', str(kernel),
        str(unit), '-o', str(binary)], check=True)
    subprocess.run([binary], check=True)
