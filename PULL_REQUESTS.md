# Pull Request Process

This document describes the process for submitting pull requests to AROS_ROM. Please also read
[CONTRIBUTING.md](CONTRIBUTING.md) for general guidance on contributing to the project.

## Scope of a pull request

Please keep each pull request focused on a single logical change where possible, and avoid
including unrelated formatting, refactoring, or other changes in the same pull request.

A pull request should also be limited to a single component or subsystem. Do not submit pull
requests that touch unrelated parts of the repository. If a change genuinely requires modifications
to more than one component, explain why in the pull request description.

Pull requests must stand on their own merits. Do not open a pull request that depends on another
pull request which has not yet been reviewed and accepted. If a change builds on work that is
still under review, wait until that work has been merged before submitting the dependent change.
If a set of changes cannot be separated, submit them as a single pull request.

## Licensing and copyright

AROS is licensed under the [AROS Public License (APL)](LICENSE). By submitting a pull request you
agree that your contribution is made available under the APL.

Code and components written for AROS are contributed to the project as a whole, and must carry
the standard AROS copyright notice:

    Copyright (C) <year range>, The AROS Development Team. All rights reserved.

Do not assign copyright of code or components you contribute to AROS to yourself, and do not add
personal copyright notices or alternative licence terms to files written for AROS. Pull requests
that do so will not be accepted.

Code derived from an external source must retain its original copyright notice and licence. Such
code is used under the terms of its own licence, and must be handled in accordance with that licence
and the intentions of its original authors, including any requirements for attribution, notice
preservation, or distribution of source. Clearly identify any such code, its origin, and its licence
in the pull request description.

If you wish to grant additional permissions for your own changesets to be used in other projects,
you may add yourself to [LICENSE.Author](LICENSE.Author). This does not change the licensing of
AROS itself.

## Checklist

1. Ensure any code that is not derived from an external source follows the [AROS coding conventions](http://developers.aros.org/documentation/styleguide.html).
   C and header source files should use Unix (LF) line endings, consistent with those conventions
   and the repository's `.astyle` configuration.
   Take special care when tidying MUI UI source layouts: the `.astyle` configuration can mangle
   these layouts, so verify that they have not been malformed.

2. Update the AROS copyright notice year in any modified source files where a copyright notice is
   present. Do not modify copyright notices in files derived from external sources unless required
   by their applicable licensing terms.

3. Make sure to bump the version numbers in any modules where required and update the appropriate
   README or other documentation if applicable.

4. Build the affected components and run relevant tests before submitting the pull request.
   Add regression tests for every bug fix and feature implementation. Tests must check observable
   behavior. For fixes, demonstrate failure before the change and success afterward where feasible.
   Register tests beneath their component test group with normal and quick targets, not directly
   beneath the global test target. Select native hardware tests through target build rules.

5. Validate the affected Amiga configurations. Record the source revision, ROM images, CPU,
   chipset, memory layout, peripherals, software, and emulator or hardware used where relevant.
   For changes affecting ROM components, build the ROM and check its size and boot behavior.
   Check graphics, audio, input, loading, and memory use when the change can affect them.
   State any configurations or scenarios that remain untested.

   Preserve classic Amiga ABI details, including structure layout, alignment, register calling
   conventions, and byte order. Host tools must still work on their supported build hosts.
   For build system changes, run `make test-host-configure` to check that
   `configure` selects `amiga-m68k` by default and rejects unsupported targets.

6. Keep target-specific implementations in the appropriate `arch/<target>/` code, selected by
   architecture build rules. Do not implement platform behavior with CPU conditionals in generic
   code: an m68k CPU alone does not identify Amiga hardware or AmigaOS. Use generic defaults with
   Amiga architecture overrides for hardware interfaces and preferences. Before submitting,
   inspect generic-file changes for target-specific conditionals and dependencies.

7. Update documentation, examples, or other supporting files where a change affects user-visible
   behaviour, interfaces, configuration, or developer usage.

8. Ensure that the pull request description clearly explains what the change does, why it is
   required, and how it was tested. Where relevant, include the AROS targets on which the change
   was tested and identify any known limitations or untested targets.

## Draft pull requests

Do not open draft pull requests. Draft pull requests will not be reviewed, and should not be opened
and left dormant. Only open a pull request once the change is complete and ready for actual review
and inclusion in the repository.

## After submitting

It is the responsibility of the pull request author to follow the progress of their pull request,
and to check whether reviewers have requested any further changes or work. Requested changes should
be addressed, or responded to, in a timely manner. Pull requests should not be left to stagnate.

Pull requests where requested changes have not been addressed within a reasonable time will be
closed without being merged.
