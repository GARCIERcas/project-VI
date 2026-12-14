// Project VI adapter: offline import closure, not a loader.
use larp_pe::ImageInfo;
use std::{
    collections::{BTreeMap, BTreeSet},
    fs::{self, File, OpenOptions},
    io::{self, BufWriter, Read, Write},
    path::{Path, PathBuf},
    process::ExitCode,
};

const MAX_FILE: u64 = 256 << 20;
const MAX_TOTAL: u64 = 512 << 20;
const MAX_ENTRIES: usize = 4096;
const MAX_IMAGES: usize = 64;
const MAX_MODULES_PER_IMAGE: usize = 512;
const MAX_EDGES: usize = 8192;

fn basename(value: &str) -> Option<String> {
    let (stem, extension) = value.rsplit_once('.')?;
    if stem.is_empty() || value.len() > 120 || value.starts_with('.') ||
        !value.bytes().all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b)) {
        return None;
    }
    let head = stem.split('.').next()?.to_ascii_uppercase();
    if matches!(head.as_str(), "CON" | "NUL" | "AUX" | "PRN") ||
        ((head.starts_with("COM") || head.starts_with("LPT")) &&
         head.len() == 4 && head.as_bytes()[3].is_ascii_digit()) {
        return None;
    }
    if !extension.eq_ignore_ascii_case("dll") && !extension.eq_ignore_ascii_case("exe") {
        return None;
    }
    Some(value.to_ascii_lowercase())
}

fn catalog(root: &Path) -> Result<BTreeMap<String, PathBuf>, Box<dyn std::error::Error>> {
    let mut files = BTreeMap::new();
    for (i, entry) in fs::read_dir(root)?.enumerate() {
        if i >= MAX_ENTRIES {
            return Err("package directory has too many entries".into());
        }
        let entry = entry?;
        let name = entry.file_name();
        let Some(key) = name.to_str().and_then(basename) else { continue };
        if files.insert(key.clone(), entry.path()).is_some() {
            return Err(format!("ambiguous file name: {key:?}").into());
        }
    }
    Ok(files)
}

fn open_regular(path: &Path) -> io::Result<File> {
    if !fs::symlink_metadata(path)?.is_file() {
        return Err(io::Error::other("expected a regular package file, not a link"));
    }
    let mut options = OpenOptions::new();
    options.read(true);
    #[cfg(target_os = "linux")]
    {
        use std::os::unix::fs::OpenOptionsExt;
        const O_NOFOLLOW: i32 = 0o400000;
        const O_NONBLOCK: i32 = 0o4000;
        options.custom_flags(O_NOFOLLOW | O_NONBLOCK);
    }
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt;
        const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
        options.custom_flags(FILE_FLAG_OPEN_REPARSE_POINT);
    }
    let file = options.open(path)?;
    let meta = file.metadata()?;
    if !meta.is_file() {
        return Err(io::Error::other("opened object is not a regular file"));
    }
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x400;
        if meta.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
            return Err(io::Error::other("package file is a reparse point"));
        }
    }
    Ok(file)
}

fn plan(root: &Path, entry: &str, out: &mut impl Write) -> Result<(), Box<dyn std::error::Error>> {
    let initial = basename(entry).filter(|s| s.ends_with(".exe"))
        .ok_or("the entry must be an .exe basename, not a path")?;
    let root = root.canonicalize()?;
    let files = catalog(&root)?;
    if !files.contains_key(&initial) {
        return Err("entry is not in the package directory".into());
    }
    let mut pending = BTreeSet::from([initial]);
    let mut visited = BTreeSet::new();
    let mut edges = BTreeMap::new();
    let mut remaining = MAX_TOTAL;
    while let Some(key) = pending.pop_first() {
        if !visited.insert(key.clone()) { continue; }
        if visited.len() > MAX_IMAGES {
            return Err("package image count exceeds the inspection limit".into());
        }
        let path = files.get(&key).ok_or("local candidate disappeared")?;
        let file = open_regular(path).map_err(|e| format!("cannot open {key:?}: {e}"))?;
        let budget = MAX_FILE.min(remaining);
        let mut bytes = Vec::new();
        file.take(budget + 1).read_to_end(&mut bytes)?;
        if bytes.len() as u64 > budget {
            return Err("inspection byte limit exceeded".into());
        }
        remaining -= bytes.len() as u64;
        let info = ImageInfo::parse(&bytes).map_err(|e| format!("cannot parse {key:?}: {e}"))?;
        if info.imports.len().saturating_add(info.delay_imports.len()) > MAX_MODULES_PER_IMAGE {
            return Err("too many import modules for one image".into());
        }
        for (kind, modules) in [("direct", info.imports), ("delay", info.delay_imports)] {
            for module in modules {
                let name = basename(&module.dll).filter(|s| s.ends_with(".dll"));
                let (dll, class) = match name {
                    Some(dll) if files.contains_key(&dll) => {
                        if !visited.contains(&dll) { pending.insert(dll.clone()); }
                        (dll, "local-candidate")
                    }
                    Some(dll) => (dll, "needs-resolver"),
                    None => return Err(format!("invalid DLL basename in {key:?}").into()),
                };
                let k = (key.clone(), kind, dll, class);
                let old = edges.entry(k).or_insert(0usize);
                *old = old.checked_add(module.entries.len()).ok_or("import count overflow")?;
                if edges.len() > MAX_EDGES {
                    return Err("dependency graph edge limit exceeded".into());
                }
            }
        }
    }
    for ((image, kind, dll, class), count) in edges {
        writeln!(out, "{image:?}\t{kind}\t{dll:?}\t{class}\t{count}")?;
    }
    writeln!(out, "ok: {} images inspected; no images executed", visited.len())?;
    Ok(())
}

fn main() -> ExitCode {
    let mut args = std::env::args_os().skip(1);
    let (Some(root), Some(entry), None) = (args.next(), args.next(), args.next()) else {
        eprintln!("usage: title_plan <trusted-package-directory> <entry.exe>");
        return ExitCode::from(2);
    };
    let Some(entry) = entry.to_str() else { return ExitCode::from(2) };
    let mut out = BufWriter::new(io::stdout().lock());
    match plan(Path::new(&root), entry, &mut out).and_then(|()| Ok(out.flush()?)) {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("plan failed: {error}");
            ExitCode::FAILURE
        }
    }
}
