# DOS and Shell stack checks

Build `test-dos-stackuse` or `test-dos-stackuse-quick` for amiga-m68k. Run the
static binaries from a fresh Shell with RAM: available and T: assigned.
The tests write results to the debug port and return 20 on failure.

- `clibounds` checks the inherited prompt and DOS string setters in
  synchronous child processes. It exercises zero, short and full-length
  fields and verifies that a rejected change preserves the old value.
- `matchstack` calls the public matcher on a filled 4 KiB stack and checks
  the deepest changed byte against a 768-byte budget. It also checks case
  handling, backtracking and negated alternatives across block boundaries,
  IoErr and the free-memory count after repeated matches.
- `shellstack` compares redirected output for populated and empty paths,
  aliases, quoting, cycles and backticks. A chain of 41 aliases is followed
  by a long line in the same child Shell. Use `shellstack SHORT` on older
  ROMs to omit that chain, which can overflow a recursive Shell.
- `stackpolicy` checks the initial CLI, explicit and inherited process
  stacks, RunCommand and an explicitly sized synchronous shell. Run it as
  the first command on a 512 KiB Chip + 512 KiB Slow floppy boot.
- `exitstack` checks that DOS Exit returns the requested result without
  writing through a native command's A2 register.
- `syncinput` starts high-priority synchronous children with a shared
  interactive input. It checks that the handler receives ownership changes
  before the child runs and after it exits.
- `bcplio` checks that BCPL read and write completions on a process port
  produce the expected private actions even with reused stack storage.

For the first-output check, boot a fresh 512 KiB Chip + 512 KiB Slow floppy
with just these lines in S:Startup-Sequence, without earlier output.

    Path
    Echo ready

The console should show the heading and C: followed by ready. With the
6 KiB default, the first write should run on the command stack. Compare the
bounds of Exec's current task at NativeConOpenWindow and NativeConWindowIO.
The `bootconsole` test's `loan`, `stack`, `child`, `pressure` and
`REMOVE` modes exercise direct output, reuse of the suspended boot
Shell stack, another process, low Chip RAM and a missing input worker.
Run each as the first command on its own disposable boot disk. The last
mode removes input.device and requires a reboot.

Copyright (C) 2026, The AROS Development Team. All rights reserved.
