"""Reject prebuilt artifacts in tracked files; untracked build outputs are ignored."""
from pathlib import Path, PurePosixPath
import subprocess
import sys

MAX_SOURCE = 1024 * 1024
SOURCE_SUFFIXES = {".yml", ".md", ".cmd", ".cpp", ".h", ".c", ".py", ".lock", ".toml", ".sha256", ".rs"}
SOURCE_EXCEPTIONS = {".gitignore", "vendor/larp/LICENSE"}
ARTIFACT_DIRS = {"build", "target", "__pycache__", "dist", "artifacts"}
LFS_POINTER = "version https://git-lfs.github.com/spec/v1"


def check(root):
    listing = subprocess.run(
        ["git", "-C", str(root), "ls-files", "--stage", "-z"],
        check=True, stdout=subprocess.PIPE, timeout=30,
    ).stdout
    count = 0
    for entry in listing.split(b"\0"):
        if not entry:
            continue
        meta, name = entry.split(b"\t", 1)
        mode, _, stage = meta.split()
        rel = PurePosixPath(name.decode("utf-8"))
        path = root.joinpath(*rel.parts)
        if mode not in {b"100644", b"100755"} or stage != b"0":
            raise ValueError(f"{rel}: expected a regular tracked file")
        if (ARTIFACT_DIRS.intersection(part.lower() for part in rel.parts[:-1])
                or (rel.suffix.lower() not in SOURCE_SUFFIXES and rel.as_posix() not in SOURCE_EXCEPTIONS)):
            raise ValueError(f"{rel}: built or packaged artifact is tracked")
        if path.is_symlink() or not path.is_file() or not path.resolve().is_relative_to(root):
            raise ValueError(f"{rel}: missing or redirected checkout file")
        with path.open("rb") as stream:
            data = stream.read(MAX_SOURCE + 1)
        if len(data) > MAX_SOURCE or b"\0" in data:
            raise ValueError(f"{rel}: expected bounded text, not a binary blob")
        try:
            content = data.decode("utf-8")
        except UnicodeDecodeError as error:
            raise ValueError(f"{rel}: tracked file is not UTF-8 text") from error
        if content.startswith(LFS_POINTER):
            raise ValueError(f"{rel}: Git LFS pointer is not a source file")
        count += 1
    if not count:
        raise ValueError("no tracked files in the selected checkout")
    return count


if __name__ == "__main__":
    try:
        if len(sys.argv) > 2:
            raise ValueError("usage: python tests/test_source_tree.py [checkout]")
        root = Path(sys.argv[1] if len(sys.argv) == 2 else ".").resolve(strict=True)
        print(f"PASS: source-only checkout ({check(root)} tracked files)")
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        raise SystemExit(f"Source-only check failed: {error}") from error
