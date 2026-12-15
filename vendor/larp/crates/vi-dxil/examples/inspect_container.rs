// SPDX-License-Identifier: GPL-3.0-or-later
//! Offline inspection of one bounded, binary stdin stream.
#![forbid(unsafe_code)]
use std::{env, io::{self, Read}, process::ExitCode};
use vi_dxil::{MAX_CONTAINER_BYTES, inspect_container};

fn main() -> ExitCode {
    if env::args_os().nth(1).is_some() {
        eprintln!("usage: inspect_container < shader.dxbc");
        return ExitCode::from(2);
    }
    let mut bytes = Vec::new();
    if let Err(error) = io::stdin().lock().take(MAX_CONTAINER_BYTES as u64 + 1)
        .read_to_end(&mut bytes)
    {
        eprintln!("stdin: {error}");
        return ExitCode::FAILURE;
    }
    match inspect_container(&bytes) {
        Ok(info) => {
            let (major, minor) = info.shader_model;
            println!("Unverified DXIL metadata: SM {major}.{minor} {info:?}");
            ExitCode::SUCCESS
        }
        Err(error) => {
            eprintln!("{error:?}");
            ExitCode::FAILURE
        }
    }
}
