// SPDX-License-Identifier: GPL-3.0-or-later
//! CPU-only structural metadata for a DXIL program or DXBC container.
//! Not an LLVM validator, signature verifier or shader execution API.
#![forbid(unsafe_code)]
#[cfg(not(target_arch = "x86_64"))]
compile_error!("the vendored DXIL parser is only supported on x64");

#[path = "../../larp-shader/src/dxil.rs"]
mod dxil;
pub use dxil::{ShaderKind, XboxExtras};

pub const MAX_PROGRAM_BYTES: usize = 4 * 1024 * 1024;
const HEADER_BYTES: usize = 24;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ShaderError {
    TooLarge,
    NotDxbc,
    Malformed(&'static str),
}

#[allow(dead_code)]
#[path = "../../larp-shader/src/dxbc.rs"]
mod dxbc;

pub const MAX_CONTAINER_BYTES: usize = 16 * 1024 * 1024;

/// Inspect one standalone 1.0 container. No digest or bitcode verification.
pub fn inspect_container(bytes: &[u8]) -> Result<Metadata, ShaderError> {
    if bytes.len() > MAX_CONTAINER_BYTES {
        return Err(ShaderError::TooLarge);
    }
    let mut container = dxbc::Container::parse(bytes)?;
    if container.version != (1, 0) || container.size != bytes.len() {
        return Err(ShaderError::Malformed("unsupported DXBC version or size"));
    }
    // Stock bounds part count to 256 and each body to the input on x64.
    let mut end = 32 + 4 * container.parts.len();
    container.parts.sort_unstable_by_key(|p| p.offset);
    let mut program = None;
    for part in container.parts {
        if part.offset < end {
            return Err(ShaderError::Malformed("overlapping part"));
        }
        end = part.offset + 8 + part.data.len();
        if part.fourcc == dxbc::FourCC::DXIL && program.replace(part.data).is_some() {
            return Err(ShaderError::Malformed("multiple DXIL parts"));
        }
    }
    inspect(program.ok_or(ShaderError::Malformed("missing DXIL part"))?)
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Metadata {
    pub kind: ShaderKind,
    pub shader_model: (u8, u8),
    pub dxil_version: u32,
    pub program_bytes: usize,
    pub bitcode_bytes: usize,
    pub standard_layout: bool,
    pub extras: XboxExtras,
}

/// Returns only metadata; the bitcode is not decoded, returned or executed.
pub fn inspect(part: &[u8]) -> Result<Metadata, ShaderError> {
    use dxbc::u32_at;
    if part.len() > MAX_PROGRAM_BYTES {
        return Err(ShaderError::TooLarge);
    }
    if part.len() < HEADER_BYTES {
        return Err(ShaderError::Malformed("truncated DXIL header"));
    }
    if (u32_at(part, 4)? as usize).checked_mul(4) != Some(part.len()) {
        return Err(ShaderError::Malformed("program size disagrees with part size"));
    }
    let start = 8usize
        .checked_add(u32_at(part, 16)? as usize)
        .filter(|&start| start >= HEADER_BYTES)
        .ok_or(ShaderError::Malformed("invalid bitcode offset"))?;
    let len = u32_at(part, 20)? as usize;
    if start.checked_add(len).is_none_or(|end| end > part.len()) {
        return Err(ShaderError::Malformed("bitcode out of bounds"));
    }
    let p = dxil::DxilProgram::parse(part)?;
    Ok(Metadata {
        kind: p.kind,
        shader_model: p.shader_model,
        dxil_version: p.dxil_version,
        program_bytes: part.len(),
        bitcode_bytes: p.bitcode.len(),
        standard_layout: p.is_standard_layout(),
        extras: p.xbox_extras(),
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn put(buf: &mut [u8], offset: usize, value: u32) {
        buf[offset..offset + 4].copy_from_slice(&value.to_le_bytes());
    }

    fn fixture() -> [u8; 28] {
        let mut f = [0; 28];
        put(&mut f, 0, (5 << 16) | 0x66);
        put(&mut f, 4, 7);
        f[8..12].copy_from_slice(b"DXIL");
        put(&mut f, 12, 0x106);
        put(&mut f, 16, 16);
        put(&mut f, 20, 4);
        f[24..28].copy_from_slice(b"BC\xc0\xde");
        f
    }

    #[test]
    fn reports_inert_metadata() {
        let m = inspect(&fixture()).unwrap();
        assert_eq!(m.kind, ShaderKind::Compute);
        assert_eq!(m.shader_model, (6, 6));
        assert_eq!(m.dxil_version, 0x106);
        assert_eq!((m.program_bytes, m.bitcode_bytes), (28, 4));
        assert!(m.standard_layout);
        assert_eq!(m.extras, XboxExtras::default());
    }

    #[test]
    fn reports_layout_markers_without_decoding() {
        let mut f = [0; 36];
        f[..24].copy_from_slice(&fixture()[..24]);
        put(&mut f, 4, 9);
        put(&mut f, 16, 20);
        f[24..].copy_from_slice(b"XDATBC\xc0\xdexbop");
        let m = inspect(&f).unwrap();
        assert!(!m.standard_layout);
        assert_eq!(m.extras, XboxExtras { xdat: true, xbop: true });
    }

    #[test]
    fn rejects_truncated_and_bounded_spans() {
        let original = fixture();
        for n in 0..original.len() {
            assert!(matches!(inspect(&original[..n]), Err(ShaderError::Malformed(_))));
        }
        for (offset, value) in [(4, u32::MAX), (16, 15), (16, u32::MAX), (20, u32::MAX)] {
            let mut f = original;
            put(&mut f, offset, value);
            assert!(matches!(inspect(&f), Err(ShaderError::Malformed(_))));
        }
        assert_eq!(inspect(&vec![0; MAX_PROGRAM_BYTES + 1]), Err(ShaderError::TooLarge));
    }

    #[test]
    fn requires_both_magic_values() {
        let original = fixture();
        for offset in [8, 24] {
            let mut f = original;
            f[offset] = 0;
            assert!(matches!(inspect(&f), Err(ShaderError::Malformed(_))));
        }
    }

    fn container() -> [u8; 84] {
        let mut b = [0; 84];
        b[..4].copy_from_slice(b"DXBC");
        put(&mut b, 20, 1);
        put(&mut b, 24, 84);
        put(&mut b, 28, 2);
        put(&mut b, 32, 48);
        put(&mut b, 36, 40);
        b[40..44].copy_from_slice(b"STAT");
        b[48..52].copy_from_slice(b"DXIL");
        put(&mut b, 52, 28);
        b[56..].copy_from_slice(&fixture());
        b
    }

    #[test]
    fn integrates_out_of_order_parts() {
        assert_eq!(inspect_container(&container()).unwrap(), inspect(&fixture()).unwrap());
        let mut b = container();
        b[56 + 8] = 0;
        assert!(inspect_container(&b).is_err());
    }

    #[test]
    fn accepts_disjoint_unaligned_parts() {
        let mut b = container().to_vec();
        b.insert(48, 0);
        put(&mut b, 24, 85);
        put(&mut b, 32, 49);
        assert_eq!(inspect_container(&b).unwrap(), inspect(&fixture()).unwrap());
    }

    #[test]
    fn rejects_ambiguous_containers() {
        let original = container();
        for n in 0..original.len() {
            assert!(inspect_container(&original[..n]).is_err());
        }
        for (pos, value) in [(0, 0), (20, 2), (24, 80), (28, 257), (32, u32::MAX),
                             (36, 16), (36, 41), (36, 48), (44, 4), (52, u32::MAX)] {
            let mut b = original;
            put(&mut b, pos, value);
            assert!(inspect_container(&b).is_err(), "{pos}: {value}");
        }
        let mut b = original;
        b[40..44].copy_from_slice(b"DXIL");
        assert_eq!(inspect_container(&b), Err(ShaderError::Malformed("multiple DXIL parts")));
        b[40..44].copy_from_slice(b"STAT");
        b[48..52].copy_from_slice(b"STAT");
        assert_eq!(inspect_container(&b), Err(ShaderError::Malformed("missing DXIL part")));
        assert_eq!(inspect_container(&vec![0; MAX_CONTAINER_BYTES + 1]), Err(ShaderError::TooLarge));
    }
}
