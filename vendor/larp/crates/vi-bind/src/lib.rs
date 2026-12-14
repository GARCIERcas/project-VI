//! An all-or-nothing import plan. It never writes an image or calls an address.
#![forbid(unsafe_code)]

use larp_pe::{ImportModule, ImportSymbol};
use std::collections::BTreeSet;

// Read-only resolver contract from the audited stock Larp snapshot.
#[path = "../../larp-loader/src/resolve.rs"]
mod upstream;
pub use upstream::{ImportResolver, Provenance, Resolution};

const SLOT_BYTES: u32 = 8; // This plan is for x64 PE only.
const MAX_IMPORTS: usize = 32768;

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Binding {
    pub slot_rva: u32,
    pub address: usize,
    pub provenance: Provenance,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub enum PlanError {
    TooManyImports,
    InvalidSlot(u32),
    DuplicateSlot(u32),
    Missing { dll: String, symbol: ImportSymbol },
}

/// Resolve exactly the required entries supplied by the caller. Missing or
/// null results return no plan. The caller must keep providers loaded and must
/// not use this metadata check as proof a slot or address is safe to write/call.
pub fn plan_required(
    resolver: &impl ImportResolver,
    imports: &[ImportModule],
    image_size: u32,
) -> Result<Vec<Binding>, PlanError> {
    let mut seen = BTreeSet::new();
    let mut plan = Vec::new();
    for module in imports {
        for entry in &module.entries {
            if plan.len() >= MAX_IMPORTS {
                return Err(PlanError::TooManyImports);
            }
            let slot = entry.iat_slot_rva;
            if slot == 0 || slot % SLOT_BYTES != 0 ||
                !slot.checked_add(SLOT_BYTES).is_some_and(|end| end <= image_size)
            {
                return Err(PlanError::InvalidSlot(slot));
            }
            if !seen.insert(slot) {
                return Err(PlanError::DuplicateSlot(slot));
            }
            let Resolution::Found { address, provenance } =
                resolver.resolve(&module.dll, &entry.symbol)
            else {
                return Err(PlanError::Missing { dll: module.dll.clone(), symbol: entry.symbol.clone() });
            };
            if address == 0 {
                return Err(PlanError::Missing { dll: module.dll.clone(), symbol: entry.symbol.clone() });
            }
            plan.push(Binding { slot_rva: slot, address, provenance });
        }
    }
    Ok(plan)
}

#[cfg(test)]
mod tests {
    use super::*;
    use larp_pe::ImportEntry;

    struct Fixture;
    impl ImportResolver for Fixture {
        fn resolve(&self, dll: &str, symbol: &ImportSymbol) -> Resolution {
            if !dll.eq_ignore_ascii_case("fixture.dll") {
                return Resolution::Missing;
            }
            match symbol {
                ImportSymbol::Name { name, .. } if name == "OnlyAllowed" =>
                    Resolution::Found { address: 0x1000, provenance: Provenance::Title },
                ImportSymbol::Ordinal(9) =>
                    Resolution::Found { address: 0, provenance: Provenance::Title },
                _ => Resolution::Missing,
            }
        }
    }

    fn import(slot: u32, symbol: ImportSymbol) -> ImportEntry {
        ImportEntry { symbol, iat_slot_rva: slot }
    }

    fn named(slot: u32, name: &str) -> ImportEntry {
        import(slot, ImportSymbol::Name { hint: 0, name: name.into() })
    }

    fn module(entries: Vec<ImportEntry>) -> ImportModule {
        ImportModule { dll: "FIXTURE.DLL".into(), entries }
    }

    #[test]
    fn exact_symbol_and_case_insensitive_provider() {
        let p = plan_required(&Fixture, &[module(vec![named(8, "OnlyAllowed")])], 16).unwrap();
        assert_eq!(p, [Binding { slot_rva: 8, address: 0x1000, provenance: Provenance::Title }]);
    }

    #[test]
    fn partial_plan_is_never_returned() {
        assert!(matches!(
            plan_required(&Fixture, &[module(vec![named(8, "OnlyAllowed"), named(16, "onlyallowed")])], 24),
            Err(PlanError::Missing { .. })
        ));
    }

    #[test]
    fn reject_null_and_unlisted_ordinals() {
        for ordinal in [9, 10] {
            let m = module(vec![import(8, ImportSymbol::Ordinal(ordinal))]);
            assert!(matches!(plan_required(&Fixture, &[m], 16), Err(PlanError::Missing { .. })));
        }
    }

    #[test]
    fn reject_bad_and_duplicate_slots() {
        for slot in [0, 7, 16, u32::MAX - 7] {
            assert_eq!(plan_required(&Fixture, &[module(vec![named(slot, "OnlyAllowed")])], 16),
                       Err(PlanError::InvalidSlot(slot)));
        }
        let m = module(vec![named(8, "OnlyAllowed"), named(8, "OnlyAllowed")]);
        assert_eq!(plan_required(&Fixture, &[m], 16), Err(PlanError::DuplicateSlot(8)));
    }
}
