# Working on AROS_ROM

This fork focuses on classic Amiga 68k compatibility and a ROM. Bring upstream
changes in selectively and retain their authorship and source commit references.
Other architectures are not development targets of this fork, but their sources
remain in the initial import while Amiga build dependencies are assessed.

## Copyright and component metadata

- Whenever editing an existing file, check its copyright notice and update the ending year to the current calendar year when needed. Preserve the original starting year, copyright holders, and license wording.
- If the edited component maintains an embedded version/date or a HISTORY/changelog section, update that metadata for functional changes according to the project's conventions. Check this before committing.

## Regression tests

- Add regression tests for every bug fix and feature implementation. For fixes, validate that the test reproduces the failure before the change and passes afterward whenever feasible. Tests must check the observable behavior, not simply mirror the implementation.
- Register regression tests beneath their component test group, with normal and quick targets. Do not attach individual child tests directly to the global test target. Select native hardware tests through the appropriate target build rules.

## Architecture-specific changes

- Keep target-specific implementations in the appropriate `arch/<target>/` code, selected through the project's architecture build rules. Do not add CPU `#ifdef` blocks to generic code to implement platform behavior.
- A CPU macro such as `__mc68000__` does not identify Amiga hardware or AmigaOS: other targets use m68k CPUs. Keep native Amiga hardware assumptions, driver interfaces, and preference defaults scoped to the Amiga target.
- Before committing, inspect changes in generic files for target-specific conditionals and dependencies; use generic defaults with architecture overrides where needed.
