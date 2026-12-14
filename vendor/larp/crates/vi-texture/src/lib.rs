#![forbid(unsafe_code)]

// The upstream module is private. Its copy routines and unvalidated
// mutable layout fields are not part of this crate's interface.
#[allow(dead_code)]
#[path = "../../larp-formats/src/texture.rs"]
mod upstream;

const MAX_SIDE: u32 = 4096;
const MAX_TILED_BYTES: u64 = 64 * 1024 * 1024;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Swizzle {
    Linear,
    Standard256,
    Display256,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    InvalidExtent,
    UnsupportedLayout,
    BufferSize,
}

/// Convert one synthetic, single-sample, one-level RGBA8 surface to tightly
/// packed host rows. This allocates at most 64 MiB, independent of input size,
/// and rejects tiled offsets outside the actual input buffer.
pub fn rgba8_to_rows(
    width: u32,
    height: u32,
    swizzle: Swizzle,
    source: &[u8],
) -> Result<Vec<u8>, Error> {
    if !(1..=MAX_SIDE).contains(&width) || !(1..=MAX_SIDE).contains(&height) {
        return Err(Error::InvalidExtent);
    }
    let swizzle = match swizzle {
        Swizzle::Linear => upstream::Swizzle::LINEAR,
        Swizzle::Standard256 => upstream::Swizzle::SW_256B_S,
        Swizzle::Display256 => upstream::Swizzle::SW_256B_D,
    };
    let layout = upstream::Layout::new(&upstream::Desc {
        dimension: upstream::Dimension::Tex2d,
        width,
        height,
        depth: 1,
        mips: 1,
        element_bytes: 4,
        block: 1,
        samples: 1,
        swizzle,
    })
    .map_err(|_| Error::UnsupportedLayout)?;
    if !layout.addressable() || layout.size > MAX_TILED_BYTES {
        return Err(Error::UnsupportedLayout);
    }
    if source.len() as u64 != layout.size {
        return Err(Error::BufferSize);
    }
    let byte_len = (width as usize) * (height as usize) * 4;
    let mut rows = Vec::new();
    rows.try_reserve_exact(byte_len).map_err(|_| Error::BufferSize)?;
    if swizzle == upstream::Swizzle::LINEAR {
        for y in 0..height {
            let from = layout.offset(0, 0, y, 0).map_err(|_| Error::UnsupportedLayout)? as usize;
            rows.extend_from_slice(source.get(from..from + width as usize * 4).ok_or(Error::BufferSize)?);
        }
    } else {
        for y in 0..height {
            for x in 0..width {
                let from =
                    layout.offset(0, x, y, 0).map_err(|_| Error::UnsupportedLayout)? as usize;
                rows.extend_from_slice(source.get(from..from + 4).ok_or(Error::BufferSize)?);
            }
        }
    }
    Ok(rows)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn padded_linear_rows() {
        let mut source = [0xffu8; 512];
        source[..8].copy_from_slice(&[1, 2, 3, 4, 5, 6, 7, 8]);
        source[256..264].copy_from_slice(&[9, 10, 11, 12, 13, 14, 15, 16]);
        assert_eq!(
            rgba8_to_rows(2, 2, Swizzle::Linear, &source).unwrap(),
            (1..=16).collect::<Vec<u8>>()
        );
    }

    #[test]
    fn standard_swizzle_crosses_horizontal_tile_boundary() {
        let mut source = [0xffu8; 512];
        // For 32-bit texels the low address bits after byte-in-pixel are
        // x0, x1, y0, y1, y2, x2. The next 8x8 tile starts at 256.
        for (byte, marker) in [(0, 1), (4, 2), (128, 5), (256, 9), (16, 11), (20, 12), (272, 19)] {
            source[byte..byte + 4].fill(marker);
        }
        let rows = rgba8_to_rows(9, 2, Swizzle::Standard256, &source).unwrap();
        assert_eq!(rows.len(), 9 * 2 * 4);
        for (pixel, marker) in [(0, 1), (1, 2), (4, 5), (8, 9), (9, 11), (10, 12), (17, 19)] {
            assert_eq!(rows[pixel * 4..pixel * 4 + 4], [marker; 4]);
        }
    }

    #[test]
    fn display_swizzle_uses_different_tile_bit_order() {
        let mut source = [0xffu8; 256];
        source[64..68].fill(42);
        let rows = rgba8_to_rows(5, 2, Swizzle::Display256, &source).unwrap();
        assert_eq!(rows[16..20], [42; 4]);
    }

    #[test]
    fn bad_dimensions_and_buffers() {
        assert_eq!(rgba8_to_rows(0, 1, Swizzle::Linear, &[]), Err(Error::InvalidExtent));
        assert_eq!(rgba8_to_rows(u32::MAX, 1, Swizzle::Linear, &[]), Err(Error::InvalidExtent));
        assert_eq!(rgba8_to_rows(1, 1, Swizzle::Standard256, &[0; 255]), Err(Error::BufferSize));
        assert_eq!(rgba8_to_rows(1, 1, Swizzle::Display256, &[0; 257]), Err(Error::BufferSize));
    }
}
