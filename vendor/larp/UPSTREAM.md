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

## Exact copy: HLE export registry; narrowed CPU heap

`crates/larp-hle/src/registry.rs` lines 1–63 were reviewed manually and
copied unchanged from the pinned snapshot, blob
`ddacc2a2e1b8b448b43820b9a3ca73a3b9744ea6`, GPL-3.0-or-later.
This is a table of named exports, not the Windows registry. Its dependencies
are the standard library and local module definitions. No system data,
user paths, networking, build scripts or procedural macros in this file.
The vi-hle adapter restricts it to the exact xmem.dll basename (ASCII
case-insensitive) and two case-sensitive symbol names; no wildcard DLLs,
ordinals, fallback to host DLLs or missing-export stubs.

`crates/vi-hle/src/xmem.rs` borrows the stock alignment shift and rule
(`crates/larp-hle/src/modules/xmem.rs` lines 215–227; exact constant and
expression at 217 and 225). Source blob
`ee4192223db6cb2194a20bcacd92fa9fbe137d85`, SHA-256
`aa5f77ed093cd1a54654bf023a6851caf0630e145edd099e1f8e7c575ea110d5`,
GPL-3.0-or-later. Stock default allocation/free implementation and their
adjacent code were inspected for the transfer, not retained: the stock free
expects metadata before the input pointer, and includes a 32-bit address
path. The new implementation has no header reads, guest hooks, GPU memory
or VirtualAlloc and retains no external dependency beyond existing
workspace crates. It returns null for unsupported attributes or exhaustion.
Free requires an exact live address and the original attributes. As with
ordinary allocators, pointers must not be used after free; reuse of an
address cannot distinguish earlier owners. This is not a sandbox or proof
of the game's actual XMem behavior.

Stock `xg.rs` swizzle suggestion was excluded: upstream documents it as a
heuristic, and its suggested layouts are not generally handled by the
current texture adapter. The title-specific loader and broad HLE remain
outside the transfer.
