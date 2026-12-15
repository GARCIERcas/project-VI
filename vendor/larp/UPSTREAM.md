# Upstream record: Larp PE reader

Source: [larpcity/larp](https://github.com/larpcity/larp), stock snapshot
[`85b5b41a99d7685823ce43854b5f524f3109f536`](https://github.com/larpcity/larp/commit/85b5b41a99d7685823ce43854b5f524f3109f536).
The repository tag is `v1c2a608-stock-original`; the commit above is the
actual snapshot we used. Larp is derived from VIctory by Marvisak and
contributors. Credit also goes to CNF and Larp contributors. See upstream
credits and the copied GPL-3.0 license in this directory. The imported
crate is licensed GPL-3.0-or-later as declared by its upstream workspace.

## Exact copy and review record

The original crate's manifest, four source files, and license are unchanged.
`UPSTREAM.sha256` lists each file, verified against the pinned GitHub files.
Source and manifest reviewed line by line:

- `crates/larp-pe/Cargo.toml`: 1–15
- `crates/larp-pe/src/lib.rs`: 1–35
- `crates/larp-pe/src/layout.rs`: 1–98
- `crates/larp-pe/src/image.rs`: 1–402
- `crates/larp-pe/src/implib.rs`: 1–66
- `crates/larp-loader/src/resolve.rs`: 1–33 (только неизменённый интерфейс)

The enclosing `Cargo.toml`, reduced `Cargo.lock`, and the example adapter
are Project VI integration files, not claimed as verbatim copies.
Project VI separately adds the `vi-bind` all-or-nothing planning adapter.
The imported resolver contract describes a stub for `Missing`; Project VI
does not import or use that stub. The stock native loader remains excluded.
The reduced lock keeps the relevant upstream dependency versions and
registry checksums. Registry dependencies were not included in the
line-by-line source review.

## Purpose and limits

Use this crate for offline metadata inspection only. It does not map
images, write relocation/import slots, call TLS callbacks, or execute
a target. Treat the parsed fields as untrusted metadata: PE parsing is
not proof that an address is safe to call, nor is acceptance a signature
or authenticity check.

The stock front end and runtime have not been imported. The stock Windows
loader and image preparation did not pass the verbatim-import gate:
the title DLL paths and cache staging are not sufficiently confined,
and stock preparation clears an integrity flag. No game files, original
executables, prebuilt Larp binary, GPU SDK or cache was included.

## Exact copy: console texture layout

`crates/larp-formats/src/texture.rs` is unchanged from the same pinned
snapshot. Reviewed manually: lines 1–520 (layout and allocation math),
521–904 (offsets, copies and formats). The upstream module includes the
AMD addrlib copyright and MIT permission notice, retained in place
alongside this repository's GPL-3.0-or-later terms.

Project VI exposes this module only through `vi-texture`, a separate,
CPU-only wrapper, and does not expose mutable layout data or use upstream
copy routines. The wrapper only handles bounded 2D RGBA8 surfaces with
one mip and one sample, for linear and two non-XOR 256-byte tiling modes.
The exact upstream file includes additional logic which the wrapper does
not call. In particular, upstream linear MSAA is not valid for this use:
the linear size calculation does not account for sampling. This is
synthetic coverage of texture memory layout, not a graphics API adapter
and not evidence of in-game texture rendering.

## Exact copy: DXIL program header reader

`crates/larp-shader/src/dxil.rs` lines 1–132 were reviewed manually and
copied unchanged from the pinned snapshot above (Git blob
`8da36be7cc855caea3ba1e83404ecb864b20affe`). It inherits the upstream
GPL-3.0-or-later license. Only the companion DXBC reader below is also included.

The Project VI `vi-dxil` wrapper supplies narrow reader/error interfaces and
exposes only bounded header metadata on x64. Xbox marker flags are hints,
not an authenticity or compatibility check. It does not interpret bitcode,
verify signatures, rewrite shaders, or submit anything to a GPU.

## Exact copy: DXBC container reader

Reviewed all lines 1–138 of `crates/larp-shader/src/dxbc.rs` at the pinned
stock commit; byte-identical Git blob `9692c76c5a7cc545d9638ee9798d835be69ddaf7`,
GPL-3.0-or-later. Only imports the wrapper error type and uses the Rust
standard library. No unsafe, build hook, proc macro, registry dependency,
network, process launch, persistence, system or user-data access in this
module. Bounds on 32-bit file fields assume the existing x64 target.
Stock accepts trailing data and does not check for overlapping parts or
duplicate DXIL entries. The private adapter limits input to 16 MiB,
requires version 1.0, exact size, disjoint part headers
outside the table and exactly one DXIL program (4 MiB limit). Other
parts remain opaque. Digest, bitcode semantics and provenance are not
verified. The example reads bounded stdin only and never opens a path.
