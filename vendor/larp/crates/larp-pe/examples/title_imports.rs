// Project VI adapter. Upstream parser in src/ is unchanged.
use larp_pe::ImageInfo;
use std::{fs::File, io::Read, path::Path, process::ExitCode};

const MAX_INPUT: u64 = 256 * 1024 * 1024;

fn inspect(path: &Path) -> Result<(), Box<dyn std::error::Error>> {
    let file = File::open(path)?;
    if !file.metadata()?.is_file() {
        return Err("a regular file is required".into());
    }
    let mut bytes = Vec::new();
    file.take(MAX_INPUT + 1).read_to_end(&mut bytes)?;
    if bytes.len() as u64 > MAX_INPUT {
        return Err("file exceeds the 256 MiB input limit".into());
    }
    let info = ImageInfo::parse(&bytes)?;
    println!("image: {} (x64)", info.subsystem_name());
    for (kind, modules) in [("import", info.imports), ("delay", info.delay_imports)] {
        for module in modules {
            for entry in module.entries {
                println!("{kind} {:?}!{:?}", module.dll, entry.symbol.to_string());
            }
        }
    }
    Ok(())
}

fn main() -> ExitCode {
    let mut args = std::env::args_os().skip(1);
    let Some(path) = args.next().filter(|_| args.next().is_none()) else {
        eprintln!("usage: title_imports <x64-pe-file>");
        return ExitCode::from(2);
    };
    match inspect(Path::new(&path)) {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("inspection failed: {error}");
            ExitCode::FAILURE
        }
    }
}
