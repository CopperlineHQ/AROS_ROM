# AROS_ROM

AROS_ROM is a fork of [AROS](https://github.com/aros-development-team/AROS)
focused on Amiga 68k compatibility and a ROM for classic Amiga hardware.

Classic software compatibility, reliable ROM booting, and the memory constraints
of Amiga machines guide development here. Changes made for other architectures,
64-bit systems, or SMP must not dictate the behavior or footprint of the Amiga
ROM.

## Priorities

- Preserve the classic Amiga APIs, ABI, structure layouts, and hardware behavior
  needed by existing applications and games.
- Improve ROM booting and compatibility on Amiga systems, including CD32.
- Keep ROM size, Chip RAM use, other memory use, and 68k performance under review.
- Add reproducible regression coverage for fixes and new features, including
  graphics, audio, input, and loading behavior where relevant.

The only build target is `amiga-m68k`. The tree includes the shared AROS
components and host tools used to cross-compile for the Amiga. The original
ports remain available in the upstream import history.

## Release ROMs

Download `aros-rom.bin` (main ROM), `aros-ext.bin` (extended ROM) and
`SHA256SUMS` from the same [release](https://github.com/CopperlineHQ/AROS_ROM/releases).
Each bank is 512 KiB. Run `sha256sum -c SHA256SUMS` in the download directory
to verify both files. The corresponding source is available at the release
tag under the [AROS Public License](LICENSE) and [component licenses](LEGAL).

Publishing a release or pre-release starts the **Release Amiga ROMs** workflow.
It builds the tagged commit for the 68000 with serial debugging disabled and
attaches the three files when the build succeeds. Re-running the workflow
replaces release assets with those same names.

After building locally, run `gmake test-host-release` in the build directory
to test packaging and simulate the upload.

## Relationship with upstream

The starting point is upstream `master` at
[`06b625d7f2a965aed05efcedad02493273697243`](https://github.com/aros-development-team/AROS/commit/06b625d7f2a965aed05efcedad02493273697243),
imported on 2026-12-02. The repository's original README commit is also preserved.
This import establishes the baseline; it does not claim that existing upstream
compatibility problems have been fixed.

Upstream changes will be selected and reviewed for their value to the Amiga ROM,
with regression checks appropriate to the affected components. Tracking upstream
is not an automatic merge policy. Remaining Amiga compatibility fixes will be
brought in separately so that each change can be reviewed and verified.

## Getting the source

```sh
git clone --recurse-submodules https://github.com/CopperlineHQ/AROS_ROM.git
cd AROS_ROM
git remote add upstream https://github.com/aros-development-team/AROS.git
```

For an existing checkout, initialize its submodules with
`git submodule update --init --recursive`.

## Building an Amiga ROM

`configure` defaults to `amiga-m68k` and a 68000 minimum CPU. Use GNU Make 4.0
or newer (`gmake` below), a host C/C++ toolchain, and the host dependencies
required by AROS configure. On macOS, ensure GNU Make also provides the `make`
command on `PATH`, because nested builds invoke it by that name.

Configure and build in a separate build directory.

```sh
mkdir -p build-amiga-m68k
cd build-amiga-m68k
../configure --target=amiga-m68k --with-serial-debug=yes
gmake -j8 includes
gmake -j8 kernel-link-amiga-m68k
```

Use `--with-cpu=68020` to set a different minimum CPU. The supported values
are `68000`, `68020`, `68030`, `68040` and `68060`.
`--enable-target-variant=classic` selects the classic variant and writes
its output to `bin/amiga-m68k-classic`.

To reuse an installed AROS m68k cross-toolchain, pass both
`--with-aros-toolchain-install=/absolute/path/to/toolchain-m68k` and
`--with-aros-toolchain=yes` to configure.
Builds may download toolchain sources and other required inputs. Host-specific
setup still follows the inherited AROS build system.

The default build writes both ROM banks beneath the build directory.

```text
bin/amiga-m68k/AROS/boot/amiga/aros-rom.bin
bin/amiga-m68k/AROS/boot/amiga/aros-ext.bin
```

Run `gmake test-host-configure` to check the target defaults, the classic
variant and rejection of unsupported targets. The tests also run as part of
`gmake test-host` and `gmake test-host-quick`.

A successful build is only the first validation step. ROM behavior must also be
checked with relevant Amiga software on hardware or an emulator, recording the
machine configuration and exact ROM revision.

## Contributing and reporting problems

Use this repository's [issues](https://github.com/CopperlineHQ/AROS_ROM/issues)
and [pull requests](https://github.com/CopperlineHQ/AROS_ROM/pulls).
See [CONTRIBUTING.md](CONTRIBUTING.md), [PULL_REQUESTS.md](PULL_REQUESTS.md),
and [AGENTS.md](AGENTS.md) for the contribution and regression requirements.

## License and acknowledgments

The inherited licenses, copyright notices, and attribution remain in effect.
See [LICENSE](LICENSE), [LICENSE.GPL](LICENSE.GPL),
[LICENSE.LGPL](LICENSE.LGPL), [LICENSE.Author](LICENSE.Author), and individual
component notices. See [ACKNOWLEDGEMENTS](ACKNOWLEDGEMENTS) for acknowledgments.
