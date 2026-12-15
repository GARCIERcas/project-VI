// Project VI test only. The companion DLL is built from tests/vi_binding_fixture.c.
#[cfg(all(windows, target_arch = "x86_64"))]
mod windows {
    use larp_pe::{ImageInfo, ImportEntry, ImportModule, ImportSymbol};
    use std::{cell::RefCell, ffi::{c_char, c_void}, fs::File, io::{self, Read}, os::windows::ffi::OsStrExt, ptr};
    use vi_bind::{ImportResolver, PlanError, Provenance, Resolution, plan_required};

    const FIXTURE: &str = "vi-binding-fixture.dll";
    const KNOWN: &str = "ViFixtureAdd";
    const DECLARED_BUT_ABSENT: &str = "ViFixtureMissing";
    const DISALLOWED: &str = "ViFixtureNotAllowed";
    const DLL_LOAD_DIR: u32 = 0x100;
    const SYSTEM32: u32 = 0x800;

    #[link(name = "kernel32")]
    unsafe extern "system" {
        fn LoadLibraryExW(name: *const u16, file: *mut c_void, flags: u32) -> *mut c_void;
        fn GetProcAddress(module: *mut c_void, name: *const c_char)
            -> Option<unsafe extern "system" fn() -> isize>;
        fn FreeLibrary(module: *mut c_void) -> i32;
    }

    #[derive(Debug, PartialEq, Eq)]
    enum Lookup {
        Resolved,
        MissingExport,
        RejectedByAllowlist,
    }

    struct Fixture {
        module: *mut c_void,
        lookups: RefCell<Vec<Lookup>>,
    }

    impl Fixture {
        fn load_from_test_build() -> io::Result<Self> {
            // Fixed companion name in the trusted, freshly built fixture directory.
            let exe = std::env::current_exe()?;
            let dir = exe.parent().ok_or_else(|| io::Error::other("no fixture directory"))?;
            let path = dir.join(FIXTURE);
            let name: Vec<_> = path.as_os_str().encode_wide().chain([0]).collect();
            // The NUL-terminated full path lives through the call; no argument selects a DLL.
            let module = unsafe { LoadLibraryExW(name.as_ptr(), ptr::null_mut(), DLL_LOAD_DIR | SYSTEM32) };
            if module.is_null() { Err(io::Error::last_os_error()) } else { Ok(Self { module, lookups: RefCell::new(Vec::new()) }) }
        }
    }

    impl Drop for Fixture {
        fn drop(&mut self) {
            // The owned handle came from LoadLibraryExW.
            let _ = unsafe { FreeLibrary(self.module) };
        }
    }

    impl ImportResolver for Fixture {
        fn resolve(&self, dll: &str, symbol: &ImportSymbol) -> Resolution {
            if !dll.eq_ignore_ascii_case(FIXTURE) {
                return Resolution::Missing;
            }
            let ImportSymbol::Name { name, .. } = symbol else { return Resolution::Missing };
            let name = match name.as_str() {
                KNOWN => c"ViFixtureAdd",
                DECLARED_BUT_ABSENT => c"ViFixtureMissing",
                _ => {
                    self.lookups.borrow_mut().push(Lookup::RejectedByAllowlist);
                    return Resolution::Missing;
                }
            };
            // Only the two documented fixture names are passed to Windows, with the module held.
            match unsafe { GetProcAddress(self.module, name.as_ptr()) } {
                Some(export) => {
                    self.lookups.borrow_mut().push(Lookup::Resolved);
                    Resolution::Found { address: export as usize, provenance: Provenance::Title }
                }
                None => {
                    self.lookups.borrow_mut().push(Lookup::MissingExport);
                    Resolution::Missing
                }
            }
        }
    }

    fn request(names: &[&str]) -> ImportModule {
        ImportModule {
            dll: FIXTURE.into(),
            entries: names.iter().enumerate().map(|(i, name)| ImportEntry {
                symbol: ImportSymbol::Name { hint: 0, name: (*name).into() },
                iat_slot_rva: u32::try_from((i + 1) * 8).expect("short fixture"),
            }).collect(),
        }
    }

    pub fn run() -> Result<(), Box<dyn std::error::Error>> {
        if std::env::args_os().len() != 1 {
            return Err("this fixture does not accept paths or arguments".into());
        }
        let fixture = Fixture::load_from_test_build()?;
        for (name, reason, diagnostic) in [
            (DECLARED_BUT_ABSENT, Lookup::MissingExport, "missing required fixture export"),
            (DISALLOWED, Lookup::RejectedByAllowlist, "disallowed required fixture export"),
        ] {
            fixture.lookups.borrow_mut().clear();
            let module = request(&[KNOWN, name]);
            let expected = PlanError::Missing {
                dll: module.dll.clone(),
                symbol: module.entries[1].symbol.clone(),
            };
            // The first import really resolved. The plan must still return only
            // the exact failing entry, not a partial vector of earlier bindings.
            match plan_required(&fixture, &[module], 24) {
                Err(actual) if actual == expected => {}
                result => return Err(format!("{diagnostic} did not reject the entire plan: {result:?}").into()),
            }
            // The generic resolver ABI returns Missing for both cases. This
            // fixture traces the distinction at its own allowlist boundary.
            if fixture.lookups.borrow().as_slice() != [Lookup::Resolved, reason] {
                return Err(format!("{diagnostic}: unexpected resolver path: {:?}", fixture.lookups.borrow()).into());
            }
            println!("PASS: {diagnostic} {FIXTURE}!{name}; no partial plan");
        }
        // The companion consumer is parsed from disk but never executed.
        // This fixture deliberately tests only its own DLL; CRT imports are outside scope.
        let consumer = std::env::current_exe()?.with_file_name("vi-binding-consumer.exe");
        const LIMIT: u64 = 8 * 1024 * 1024;
        let mut bytes = Vec::new();
        File::open(consumer)?.take(LIMIT + 1).read_to_end(&mut bytes)?;
        if bytes.len() as u64 > LIMIT { return Err("fixture consumer is too large".into()); }
        let info = ImageInfo::parse(&bytes)?;
        let mut modules = info.imports.into_iter().filter(|m| m.dll.eq_ignore_ascii_case(FIXTURE));
        let module = modules.next().ok_or("consumer lacks the fixture import")?;
        if modules.next().is_some() || module.entries.len() != 1 ||
            !matches!(&module.entries[0].symbol, ImportSymbol::Name { name, .. } if name == KNOWN)
        {
            return Err("unexpected consumer import list".into());
        }
        let plan = plan_required(&fixture, &[module], info.size_of_image)
            .map_err(|why| format!("known fixture export was not resolved: {why:?}"))?;
        // This is the one ABI checked against the C source we just built.
        // No imported type or guest-provided name controls the call signature.
        let add: unsafe extern "system" fn(u32, u32) -> u32 =
            unsafe { std::mem::transmute(plan[0].address) };
        if unsafe { add(19, 23) } != 42 {
            return Err("fixture export returned the wrong value".into());
        }
        println!("PASS: real fixture export returned 42; absent and disallowed exports rejected");
        Ok(())
    }
}

#[cfg(all(windows, target_arch = "x86_64"))]
fn main() -> std::process::ExitCode {
    if let Err(error) = windows::run() {
        eprintln!("fixture failed: {error}");
        return std::process::ExitCode::FAILURE;
    }
    std::process::ExitCode::SUCCESS
}

#[cfg(not(all(windows, target_arch = "x86_64")))]
fn main() {
    eprintln!("the DLL fixture requires Windows x64");
    std::process::exit(2);
}
