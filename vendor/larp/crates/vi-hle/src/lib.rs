//! An exact import resolver for the linked HLE implementation. Never loads
//! DLLs, changes an image or substitutes missing imports with success.
#![cfg_attr(not(test), forbid(unsafe_code))]
#[cfg(not(target_arch = "x86_64"))]
compile_error!("vi-hle implements only the x86-64 ABI");

use larp_pe::ImportSymbol;
use vi_bind::{ImportResolver, Provenance, Resolution};

#[path = "../../larp-hle/src/registry.rs"]
mod stock_registry;
pub use stock_registry::{HleExport, HleModule};
mod xmem;

const DLL: &str = "xmem.dll";

mod modules {
    use super::*;
    pub(crate) fn all() -> Vec<HleModule> {
        vec![HleModule {
            name: "xmem",
            dlls: &[DLL],
            exports: vec![hle_export!(XMemAllocDefault), hle_export!(XMemFreeDefault)],
        }]
    }

    // The Rust name is the exported name used by the stock registry macro.
    use crate::xmem::{XMemAllocDefault, XMemFreeDefault};
}

#[derive(Default)]
pub struct StockHle;

impl ImportResolver for StockHle {
    fn resolve(&self, dll: &str, symbol: &ImportSymbol) -> Resolution {
        if !dll.eq_ignore_ascii_case(DLL) {
            return Resolution::Missing;
        }
        let ImportSymbol::Name { name, .. } = symbol else { return Resolution::Missing };
        match stock_registry::lookup(dll, name) {
            Some(address) if address != 0 => Resolution::Found { address, provenance: Provenance::Hle },
            _ => Resolution::Missing,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use larp_pe::{ImportEntry, ImportModule};
    use std::ffi::c_void;
    use vi_bind::plan_required;

    #[test]
    fn exact_registry_drives_bounded_native_allocation() {
        let symbol = |name: &str| ImportSymbol::Name { name: name.into(), hint: 0 };
        let alloc = symbol("XMemAllocDefault");
        let free = symbol("XMemFreeDefault");
        for (dll, name) in [
            ("./xmem.dll", &alloc), ("xmem.dll.extra", &free),
            ("xmem.dll", &symbol("XMemAlloc")), ("xmem.dll", &symbol("xmemfreedefault")),
            ("xmem.dll", &ImportSymbol::Ordinal(1)),
        ] {
            assert_eq!(StockHle.resolve(dll, name), Resolution::Missing);
        }

        let imports = [ImportModule {
            dll: "XMEM.DLL".into(),
            entries: vec![
                ImportEntry { symbol: alloc, iat_slot_rva: 8 },
                ImportEntry { symbol: free, iat_slot_rva: 16 },
            ],
        }];
        let plan = plan_required(&StockHle, &imports, 32).unwrap();
        assert_eq!(plan.len(), 2);
        assert!(plan.iter().all(|item| item.provenance == Provenance::Hle));
        let allocate: extern "system" fn(usize, u64) -> *mut c_void = xmem::XMemAllocDefault;
        let release: extern "system" fn(*mut c_void, u64) = xmem::XMemFreeDefault;
        assert_eq!(plan[0].address, allocate as *const () as usize);
        assert_eq!(plan[1].address, release as *const () as usize);

        assert!(allocate(0, 0).is_null());
        assert!(allocate(usize::MAX, 0).is_null());
        assert!(allocate(4, 1 << 33).is_null());
        assert!(allocate(4, 13 << 24).is_null());
        let attrs = 12 << 24;
        let memory = allocate(64, attrs);
        assert!(!memory.is_null());
        assert_eq!(memory.addr() % 4096, 0);
        release(memory, 0); // Wrong attributes must not free a live block.
        release(memory.cast::<u8>().wrapping_add(1).cast(), attrs);
        // SAFETY: memory names a live 64-byte block; no other thread uses it.
        unsafe {
            memory.cast::<u8>().write(0x5a);
            assert_eq!(memory.cast::<u8>().read(), 0x5a);
        }
        release(memory, attrs);
        release(memory, attrs); // Unknown addresses need no dereference.

        let mut blocks = Vec::new();
        for _ in 0..256 {
            let ptr = allocate(1, 0);
            assert!(!ptr.is_null());
            assert_eq!(ptr.addr() % 16, 0);
            blocks.push(ptr);
        }
        assert!(allocate(1, 0).is_null());
        for ptr in blocks {
            release(ptr, 0);
        }
        let block = allocate(1, 0);
        assert!(!block.is_null());
        release(block, 0);
    }
}
