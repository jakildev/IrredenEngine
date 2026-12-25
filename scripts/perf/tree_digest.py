"""Content digest of a directory tree, for the provenance of a measured run."""

from __future__ import annotations

import hashlib
from pathlib import Path


def directory_digest(directory: Path) -> str:
    if not directory.is_dir():
        raise FileNotFoundError(directory)
    digest = hashlib.sha256()
    for path in sorted(p for p in directory.rglob("*") if p.is_file()):
        name = path.relative_to(directory).as_posix().encode()
        digest.update(len(name).to_bytes(8, "little"))
        digest.update(name)
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    return digest.hexdigest()
