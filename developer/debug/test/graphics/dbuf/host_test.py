#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Run the graphics.library queue, free and VBlank routines on the host."""
import argparse
from pathlib import Path
import shlex
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--cc', default='cc')
parser.add_argument('--source', type=Path, help='alternative freedbufinfo.c')
args = parser.parse_args()
here = Path(__file__).resolve().parent
graphics = here.parents[4] / 'rom/graphics'
init = (graphics / 'graphics_init.c').read_text()
release = (args.source or graphics / 'freedbufinfo.c').read_text()
start = init.index('AROS_INTH1(TOF_VBlank,')
end = init.index('\n}', init.index('void internal_QueueDBufInfo(', start)) + 2
body = release[release.index('    AROS_LIBFUNC_INIT'):release.index('    AROS_LIBFUNC_EXIT')]
with tempfile.TemporaryDirectory(prefix='aros-dbuf-') as tmp:
    source = Path(tmp) / 'dbuf.c'
    source.write_text('#include "host_support.h"\n' + init[start:end] +
                      '\nstatic void release(struct DBufInfo *db, struct GfxBase *GfxBase)\n{\n' +
                      body + '}\n#include "test.c"\n')
    binary = Path(tmp) / 'test'
    subprocess.run(shlex.split(args.cc) + ['-std=c11', '-O1', '-I', str(here),
                   str(source), '-o', str(binary)], check=True)
    # A cycle in the pending list can hang FreeDBufInfo with interrupts off.
    try:
        subprocess.run([str(binary)], check=True, timeout=5)
    except subprocess.TimeoutExpired:
        raise SystemExit("DBufInfo: timed out waiting for free or VBlank")
