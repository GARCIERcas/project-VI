//! CPU-only host heap; no game allocation hooks or GPU/virtual memory.
#![allow(non_snake_case)]

use std::ffi::c_void;
use std::ptr::null_mut;
use std::sync::Mutex;

const MAX_BLOCK: usize = 8 * 1024 * 1024;
const MAX_TOTAL: usize = 64 * 1024 * 1024;
const MAX_BLOCKS: usize = 256;
const MAX_ALIGNMENT: usize = 4096;

// Alignment shift and expression taken from pinned stock xmem.rs L217,225.
const ALIGNMENT_SHIFT: u64 = 24;
const ALIGNMENT_MASK: u64 = 0x1f << ALIGNMENT_SHIFT;

fn alignment(attributes: u64) -> Option<usize> {
    if attributes & !ALIGNMENT_MASK != 0 {
        return None;
    }
    let align = 1usize << (attributes >> ALIGNMENT_SHIFT & 0x1f).max(4);
    (align <= MAX_ALIGNMENT).then_some(align)
}

struct Block {
    address: usize,
    attributes: u64,
    storage: Vec<u8>,
}

struct Heap {
    blocks: [Option<Block>; MAX_BLOCKS],
    committed: usize,
}

static HEAP: Mutex<Heap> = Mutex::new(Heap {
    blocks: [const { None }; MAX_BLOCKS],
    committed: 0,
});

pub(crate) extern "system" fn XMemAllocDefault(size: usize, attributes: u64) -> *mut c_void {
    if size == 0 || size > MAX_BLOCK {
        return null_mut();
    }
    let Some(align) = alignment(attributes) else { return null_mut() };
    let Ok(mut heap) = HEAP.lock() else { return null_mut() };
    let Some(slot) = heap.blocks.iter().position(Option::is_none) else { return null_mut() };
    // These values are bounded above, and one alignment minus one byte
    // suffices to find a correctly aligned interior slice of length size.
    let bytes = size + align - 1;
    if bytes > MAX_TOTAL - heap.committed {
        return null_mut();
    }
    let mut storage = Vec::new();
    if storage.try_reserve_exact(bytes).is_err() || storage.capacity() > MAX_TOTAL - heap.committed {
        return null_mut();
    }
    storage.resize(bytes, 0);
    let base = storage.as_mut_ptr();
    let offset = base.addr().wrapping_neg() & (align - 1);
    let user = base.wrapping_add(offset);
    heap.committed += storage.capacity();
    heap.blocks[slot] = Some(Block { address: user.addr(), attributes, storage });
    user.cast()
}

pub(crate) extern "system" fn XMemFreeDefault(address: *mut c_void, attributes: u64) {
    if address.is_null() || alignment(attributes).is_none() {
        return;
    }
    let Ok(mut heap) = HEAP.lock() else { return };
    let Some(slot) = heap.blocks.iter().position(|entry| {
        entry.as_ref().is_some_and(|block| {
            block.address == address.addr() && block.attributes == attributes
        })
    }) else { return };
    if let Some(block) = heap.blocks[slot].take() {
        heap.committed -= block.storage.capacity();
    }
}
