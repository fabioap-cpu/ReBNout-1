"""Check a source checkout, release folder or ZIP without extracting or following links."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import stat
import struct
import subprocess
import unicodedata
import zipfile


# The compiler is self-contained. No local work directories, generated code,
# title data, user settings or other files from a previous run belong here.
RELEASE_FILES = set("""
Burnout2.exe dxcompiler.dll dxil.dll
compiler/clang.exe compiler/lld-link.exe compiler/xbe_recomp.exe compiler/Burnout2.lib
compiler/LLVM-LICENSE.txt compiler/config/game.toml
compiler/include/cpu/x86_context.h compiler/include/cpu/x86_ops.h
assets/LEIA-ME.txt docs/BUILD.md README.md NOTICE.md LICENSE.txt THIRD_PARTY.txt
release-info.json settings.toml licenses/XboxXBERecomp-MIT.txt
""".split())
RELEASE_FILES.update(f"compiler/include/freestanding/{h}" for h in ("cmath", "cstdint", "cstring", "limits", "type_traits"))
RELEASE_FILES.update(f"compiler/xdk/{v}/layout.toml" for v in (4831, 5344, 5659, 5849))
RELEASE_FILES.update(f"licenses/DXC-LICENSE-{n}.txt" for n in ("LLVM", "MIT", "MS"))
RELEASE_FILES.update(d + lib for d in ("", "compiler/") for lib in ("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll"))
RELEASE_DIRS = {str(d) for n in RELEASE_FILES for d in PurePosixPath(n).parents}

SOURCE_EXT = {".bat", ".cmake", ".cpp", ".def", ".h", ".hpp", ".hlsl", ".inl",
              ".json", ".md", ".ps1", ".py", ".toml", ".txt"}
SOURCE_NAMES = {".gitattributes", ".gitignore", "LICENSE", "SDK_VERSION", "cmath",
                "cstdint", "cstring", "limits", "type_traits"}
EXCLUDED = set("""
.git .ssh .aws .azure .cache .config .vs .vscode analysis assets build checkpoints
compiler crashdumps dist generated hdd logs out saves screenshots textures third_party work _deps
""".split())
PRIVATE_FILES = {".env", ".netrc", "_netrc", ".git-credentials", ".npmrc", "credentials",
                 "credentials.json", "secrets.json", "id_rsa", "id_ed25519", "auth.json"}
RESERVED = re.compile(r"(?i)^(?:CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|(?:COM|LPT)[1-9\u00b9\u00b2\u00b3])(?:\..*)?$")
# Match local drive paths, including escaped strings, but keep the console's
# D: drive reference to default.xbe reference and public URLs valid.
PRIVATE_PATH = re.compile(r"(?i)(?<!\w)[a-z]:/+(?!/+|default\.xbe\b)[^\s/]+|/(?:users|home)/[\w.-]+/")
CREDENTIAL = re.compile(
    r"-----BEGIN (?:[A-Z0-9 ]+ )?PRIVATE KEY-----"
    r"|(?:gh[pousr]_|github_pat_)[a-zA-Z0-9_]{20,}|AKIA[A-Z0-9]{16}"
    r"|(?i:https?://[^\s/@]+@|authorization\s*:\s*bearer\s+\S{8,})"
    r"|(?im:^[ \t]*[\"']?(?:password|passwd|(?:access[_-]?)?token|api[_-]?key|"
    r"client[_-]?secret|gh[_-]?token|github[_-]?token|aws_secret_access_key|join_ip)[\"']?\s*[:=]\s*[\"']?[^\s\"']{4,})"
)


def inspect_host(data):
    """Read PE directories of our host only. Vendor tools have their own debug paths."""
    def read(fmt, offset):
        return struct.unpack_from("<" + fmt, data, offset)

    pe, = read("I", 0x3c)
    if data[:2] != b"MZ" or data[pe:pe+4] != b"PE\0\0":
        raise ValueError("invalid host executable")
    machine, count = read("HH", pe + 4)
    optional_size, = read("H", pe + 20)
    optional = pe + 24
    if machine != 0x8664 or read("H", optional)[0] != 0x20b or optional_size < 112 + 7 * 8:
        raise ValueError("expected a Windows x64 host")
    sections = optional + optional_size

    def directory(index):
        rva, size = read("II", optional + 112 + 8 * index)
        if not (rva or size):
            return 0, 0
        for i in range(count):
            va, raw_size, raw = read("III", sections + i * 40 + 12)
            offset = rva - va
            if 0 <= offset and 0 < size <= raw_size - offset and raw + offset + size <= len(data):
                return raw + offset, size
        raise ValueError("invalid host PE directory")

    base, size = directory(2)  # IMAGE_DIRECTORY_ENTRY_RESOURCE
    if size:
        entries = sum(read("HH", base + 12))
        if 16 + 8 * entries > size:
            raise ValueError("invalid host resources")
        if any(read("I", base + 16 + 8 * i)[0] in (3, 14) for i in range(entries)):
            raise ValueError("host contains an embedded icon, possibly derived from the game")

    base, size = directory(6)  # IMAGE_DIRECTORY_ENTRY_DEBUG
    if size % 28:
        raise ValueError("invalid host debug directory")
    for pos in range(base, base + size, 28):
        kind, length, _, offset = read("IIII", pos + 12)
        if kind != 2:  # IMAGE_DEBUG_TYPE_CODEVIEW
            continue
        record = data[offset:offset + length]
        start = {b"RSDS": 24, b"NB10": 16}.get(record[:4])
        if not start or len(record) != length or record[start:].rstrip(b"\0").lower() != b"burnout2.pdb":
            raise ValueError("private or invalid CodeView path, link with /pdbaltpath:Burnout2.pdb")


def source_bytes(root, path, oid):
    data = path.read_bytes()
    # A clean working file must not hide a different file staged for commit.
    # Skip a second Git read for unchanged files and routine Windows CRLF conversion.
    for content in (data, data.replace(b"\r\n", b"\n")):
        blob = f"blob {len(content)}\0".encode() + content
        if hashlib.sha1(blob).hexdigest() == oid:
            return data
    staged = subprocess.check_output(["git", "--no-optional-locks", "cat-file", "blob", oid], cwd=root.absolute())
    check_text(staged)
    return data


def safe_name(name):
    parts = name.replace("\\", "/").split("/")
    if any(not p or p in (".", "..") or p.endswith((" ", ".")) or RESERVED.fullmatch(p)
           or re.search(r'[\x00-\x1f<>:"|?*]', p) for p in parts):
        raise ValueError("unsafe path")
    return "/".join(parts)


def check_text(data):
    try:
        text = data.decode("utf-8-sig")
    except UnicodeError:
        raise ValueError("expected UTF-8 text") from None
    if "\x00" in text or data.startswith((b"XBEH", b"MZ", b"PK\x03\x04", b"!<arch>")):
        raise ValueError("binary or game data in text file")
    if PRIVATE_PATH.search(text.replace("\\", "/")):
        raise ValueError("private or absolute path")
    if CREDENTIAL.search(text):
        raise ValueError("possible credential")


class Audit:
    def __init__(self, kind):
        self.kind = kind
        self.names = set()
        self.files = set()
        self.dirs = set()
        self.seen = set()
        self.errors = []
        self.total = 0

    def entry(self, raw, size, read, *, directory=False, link=False):
        try:
            if link:
                raise ValueError("link, reparse point or special file")
            name = safe_name(raw)
            path = PurePosixPath(name)
            key = unicodedata.normalize("NFC", name).casefold()
            parents = {str(p) for p in PurePosixPath(key).parents}
            if key in self.seen or parents & self.files or (not directory and key in self.dirs):
                raise ValueError("duplicate or conflicting path")
            self.seen.add(key)
            self.dirs.update(parents)
            if self.kind == "release":
                allowed = RELEASE_DIRS if directory else RELEASE_FILES
                if name not in allowed and not (not directory and path.parent == PurePosixPath("docs") and path.suffix == ".md"):
                    raise ValueError("unexpected release entry")
            elif any(s in EXCLUDED or s in PRIVATE_FILES or s.startswith(".env.") for s in key.split("/")):
                raise ValueError("private, generated or game content")
            elif not directory:
                if path.suffix.lower() not in SOURCE_EXT and path.name not in SOURCE_NAMES:
                    raise ValueError("unexpected source file type")
                if path.name.casefold() == "settings.toml" and not (key == "release/settings.toml" or key.endswith("/release/settings.toml")):
                    raise ValueError("personal settings")
                if re.fullmatch(r"x86_(?:recomp.*|func_mapping)\.cpp", path.name, re.I):
                    raise ValueError("generated game partition")
            if directory:
                if size:
                    raise ValueError("nonempty directory record")
                return

            self.files.add(key)
            self.names.add(name)
            if size > 256 * 1024**2 or self.total + size > 768 * 1024**2:
                raise ValueError("unexpected distribution size")
            self.total += size
            data = read()
            if len(data) != size or (self.kind == "release" and not data):
                raise ValueError("truncated or empty file")
            if name == "Burnout2.exe":
                inspect_host(data)
            elif path.suffix.lower() in {".dll", ".exe", ".lib"}:
                magic = b"!<arch>\n" if path.suffix.lower() == ".lib" else b"MZ"
                if not data.startswith(magic):
                    raise ValueError("unexpected binary format")
            else:
                check_text(data)
        except (ValueError, struct.error, OSError, RuntimeError, zipfile.BadZipFile) as exc:
            self.errors.append(f"{raw}: {exc}")

    def archive(self, archive):
        for info in archive.infolist():
            name = info.orig_filename.replace("\\", "/")
            directory = name.endswith("/")
            mode = stat.S_IFMT(info.external_attr >> 16)
            link = mode not in (0, stat.S_IFDIR if directory else stat.S_IFREG)
            link |= bool(info.external_attr & stat.FILE_ATTRIBUTE_REPARSE_POINT)
            self.entry(name[:-1] if directory else name, info.file_size, lambda: archive.read(info),
                       directory=directory, link=link)

    def checkout(self, root):
        # Audit the files Git would publish, never ignored working files such as assets/.
        listed = subprocess.check_output(["git", "--no-optional-locks", "ls-files", "--stage", "-z"], cwd=root.absolute())
        for record in listed.decode("utf-8").split("\0"):
            if not record:
                continue
            meta, name = record.split("\t", 1)
            mode, oid, stage = meta.split()
            if mode not in ("100644", "100755") or stage != "0":
                self.errors.append(name + ": link, submodule or unmerged entry")
                continue
            path = root
            for part in safe_name(name).split("/"):
                path /= part
                info = path.lstat()
                if linked(info):
                    raise ValueError(name + ": link or reparse point")
            self.entry(name, info.st_size, lambda: source_bytes(root, path, oid), link=not stat.S_ISREG(info.st_mode))

    def folder(self, root, rel=""):
        for path in (root / rel).iterdir():
            name = path.relative_to(root).as_posix()
            info = path.lstat()
            directory = stat.S_ISDIR(info.st_mode)
            link = linked(info) or not (directory or stat.S_ISREG(info.st_mode))
            self.entry(name, 0 if directory else info.st_size, path.read_bytes, directory=directory, link=link)
            if directory and not link and name in RELEASE_DIRS:
                self.folder(root, name)

    def report(self):
        if not self.names:
            self.errors.append("No files were audited")
        if self.kind == "release":
            self.errors.extend(f"{n}: required file missing" for n in sorted(RELEASE_FILES - self.names))
        return dict(kind=self.kind, files=len(self.names), bytes=self.total, errors=self.errors)


def linked(info):
    return stat.S_ISLNK(info.st_mode) or bool(getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    parser.add_argument("--kind", choices=("source", "release"), required=True)
    args = parser.parse_args()
    audit = Audit(args.kind)
    try:
        if linked(args.path.lstat()):
            raise ValueError("input is a link or reparse point")
        if args.path.is_file():
            with zipfile.ZipFile(args.path) as archive:
                audit.archive(archive)
        elif args.kind == "source":
            audit.checkout(args.path)
        else:
            audit.folder(args.path)
    except (ValueError, OSError, subprocess.CalledProcessError, zipfile.BadZipFile) as exc:
        audit.errors.append(str(exc))
    print(json.dumps(audit.report(), indent=2))
    return int(bool(audit.errors))


if __name__ == "__main__":
    raise SystemExit(main())
