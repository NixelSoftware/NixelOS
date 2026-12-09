#!/usr/bin/env python3
"""Build the raw BIOS boot area and a journal-free ext4 data partition.

Uses e2fsprogs (mke2fs/debugfs) when available and otherwise falls back to the
dependency-free writer in tools/ext4_builder.py, so Windows builds need no
external filesystem tools. The deliberately small feature set is shared with
src/kernel/fs.c.
"""
import os
from pathlib import Path
import hashlib
import shutil
import struct
import subprocess
import sys
import tempfile

from tools.disk_layout import (
    SECTOR_SIZE, FILESYSTEM_LBA, STAGE2_LBA, STAGE2_SECTORS, validate_kernel,
)

DEFAULT_SIZE_MB = 96
BUNDLED_FILES = [
    "ncc.bin", "designer.bin", "camera.bin", "calc.bin", "files.bin", "mines.bin",
    "ping.bin", "netdiag.bin", "image.bmp",
    "http_test.bin", "curl.bin", "browser.bin", "crash_debug.bin",
    "userhello.bin", "sound.bin", "oobe.bin", "setwall.bin",
    "pkg.bin", "syndig.bin", "resources/quark.cfg",
    "pkg_arm.bin", "notepad.bin",
    "irc.bin", "mail.bin", "lspci.bin", "demo3d.bin", "glcube.bin", "glscene.bin", "doom.bin", "doom1.wad", "doom.wad", "doom2.wad",
    "resources/default_user.bmp", "resources/chess.bmp", "resources/twoballs.bmp",
    "resources/purpleaero.bmp", "resources/firstlight.bmp", "resources/opsec.bmp", "resources/gem.bmp",
    "taskmgr.bin", "tunnel.bin", "nixelcraft.bin", "userhello_arm.bin", "memtest_arm.bin", "crashtest_arm.bin", "files_arm.bin", "calc_arm.bin", "mines_arm.bin", "hexview_arm.bin", "taskmgr_arm.bin", "sysdiag_arm.bin", "chess_arm.bin", "oobe_arm.bin", "setwall_arm.bin", "ping_arm.bin", "netdiag_arm.bin", "http_test_arm.bin", "curl_arm.bin", "irc_arm.bin", "telnetd_arm.bin", "tunnel_arm.bin", "lspci_arm.bin", "demo3d_arm.bin", "crash_debug_arm.bin", "shutdown_arm.bin", "reboot_arm.bin", "ncc_arm.bin", "sound_arm.bin"
]
SBIN_FILES = {
    "shutdown.bin", "reboot.bin", "panictest.bin", "floppy_debug.bin", "sysdiag.bin",
    "qksrv.bin", "qkftp.bin", "telnetd.bin",
}
PASSWORD_ROUNDS = 600000


def account_database():
    def record(uid, gid, name, home, enabled, password=None):
        salt = os.urandom(16) if password else bytes(16)
        digest = (hashlib.pbkdf2_hmac("sha256", password.encode(), salt,
                                      PASSWORD_ROUNDS, 32)
                  if password else bytes(32))
        data = struct.pack("<HH32s64sB16s32s", uid, gid, name.encode("ascii"),
                           home.encode("ascii"), enabled, salt, digest)
        return data + bytes(150 - len(data))
    records = [
        record(0, 0, "root", "/root", 1, "banana"),
        record(1000, 1000, "user", "/home/user", 1, "user"),
        record(1, 1, "system", "/var/lib/nixel", 0),
        record(65534, 65534, "nobody", "/tmp", 0),
    ]
    records += [bytes(150) for _ in range(16 - len(records))]
    return struct.pack("<I", 1) + b"".join(records)


def inode_metadata(path, name, directories, file_modes=None):
    owner, mode = (file_modes or {}).get(name, directories.get(name, (
        1000 if name.startswith("var/www/") or name == "var/log/quark.log" else 0,
        0o755 if path.suffix == ".bin" else 0o644)))
    if name == "etc/time.cfg":
        mode = 0o777
    kind = 0o40000 if path.is_dir() else 0o100000
    return owner, kind | mode



def stage_firmware(root, directories, source=Path("firmware")):
    """Copy user-supplied firmware into the image, retaining vendor subfolders."""
    if not source.exists():
        return
    destinations = set()
    for path in sorted(source.rglob("*")):
        relative = path.relative_to(source)
        if any(part.startswith(".") for part in relative.parts) or relative.name == "README.md":
            continue
        if path.is_symlink():
            raise ValueError(f"Firmware must be a regular file or directory: {path}")
        for part in relative.parts:
            if len(part.encode()) >= 32 or any(c in part for c in '\n\r"\\'):
                raise ValueError(f"Unsupported firmware filename: {path}")
        destination = root / "lib/firmware" / relative
        name = destination.relative_to(root).as_posix()
        if name.lower() in destinations:
            raise ValueError(f"Duplicate firmware filename: {path}")
        destinations.add(name.lower())
        if path.is_dir():
            destination.mkdir(mode=0o755)
            directories[name] = (0, 0o755)
        elif path.is_file():
            shutil.copyfile(path, destination)
            destination.chmod(0o644)
        else:
            raise ValueError(f"Firmware must be a regular file or directory: {path}")


def main(output, nogui=False, installer=False, size_mb=None, locale="en"):
    total_mb = size_mb if size_mb else (128 if installer else DEFAULT_SIZE_MB)
    total_sectors = total_mb * 1024 * 1024 // SECTOR_SIZE
    missing = [tool for tool in ("mke2fs", "debugfs") if not shutil.which(tool)]
    if missing:
        print("[INFO] " + ", ".join(missing) +
              " not found; using the built-in ext4 writer.")
    kernel = Path("src/kernel/kernel.bin")
    if kernel.exists():
        validate_kernel(kernel.stat().st_size)
    disk = bytearray(total_sectors * SECTOR_SIZE)
    for name, lba, exact in (("src/boot.bin", 0, 512),
                             ("src/boot_stage2.bin", STAGE2_LBA, STAGE2_SECTORS * 512)):
        path = Path(name)
        if not path.exists():
            continue
        data = path.read_bytes()
        if exact is not None and len(data) != exact:
            raise ValueError(f"{path} must be exactly {exact} bytes")
        disk[lba * 512:lba * 512 + len(data)] = data

    # Unique MBR identity, also used for BIOS-to-ATA boot-drive discovery.
    disk[440:444] = os.urandom(4)
    disk[446:510] = bytes(64)
    sectors = total_sectors - FILESYSTEM_LBA
    struct.pack_into("<B3sB3sII", disk, 446, 0x80, b"\xfe\xff\xff", 0x83,
                     b"\xfe\xff\xff", FILESYSTEM_LBA, sectors)
    disk[510:512] = b"\x55\xaa"
    with tempfile.TemporaryDirectory(prefix="nixel-ext4-") as directory:
        work = Path(directory)
        root = work / "root"
        root.mkdir(mode=0o755)
        directories = {
            "boot": (0, 0o755), "dev": (0, 0o755), "proc": (0, 0o555),
            "sys": (0, 0o555), "run": (0, 0o755), "tmp": (0, 0o1777),
            "mnt": (0, 0o755), "media": (0, 0o755), "opt": (0, 0o755),
            "srv": (0, 0o755), "etc": (0, 0o755), "home": (0, 0o755),
            "home/user": (1000, 0o750), "root": (0, 0o700),
            "usr": (0, 0o755), "usr/bin": (0, 0o755), "usr/sbin": (0, 0o755),
            "usr/lib": (0, 0o755), "usr/lib/nixel": (0, 0o755), "usr/local": (0, 0o755),
            "usr/local/bin": (0, 0o755), "usr/share": (0, 0o755),
            "usr/share/nixel": (0, 0o755), "usr/share/nixel/audio": (0, 0o755), "usr/share/nixel/keymaps": (0, 0o755),
            "usr/share/nixel/sdk": (0, 0o755),
            "usr/share/nixel/images": (0, 0o755), "usr/share/games": (0, 0o755),
            "usr/share/time": (0, 0o755),
            "usr/share/games/doom": (0, 0o755), "var": (0, 0o755),
            "var/log": (0, 0o755), "var/cache": (0, 0o755), "var/lib": (0, 0o755),
            "var/lib/nixel": (1000, 0o755), "var/www": (1000, 0o755), "sbin": (0, 0o755),
            "bin": (0, 0o755), "lib": (0, 0o755), "lib/firmware": (0, 0o755),
            "etc/services": (0, 0o755)
        }
        if installer:
            directories["etc/accounts"] = (0, 0o700)
        for home, owner in (("home/user", 1000), ("root", 0)):
            for child in ("Desktop", "Documents", "Downloads", "Pictures", "Pictures/Wallpapers", "Music",
                          ".config", ".config/desktop", ".config/desktop/layout", ".config/doom"):
                directories[f"{home}/{child}"] = (owner, 0o755 if not child.startswith(".") else 0o700)
        for name, (_, mode) in directories.items():
            (root / name).mkdir(mode=mode)
            (root / name).chmod(mode)
        if kernel.exists():
            shutil.copyfile(kernel, root / "boot/kernel.bin")
            (root / "boot/kernel.bin").chmod(0o644)
        if not installer:
            stage_firmware(root, directories)
        sdk_runtime = Path("sdkhost.bin")
        if sdk_runtime.is_file():
            shutil.copyfile(sdk_runtime, root / "usr/lib/nixel/sdkhost.bin")
            (root / "usr/lib/nixel/sdkhost.bin").chmod(0o644)
        shutil.copyfile("src/sdk/nixel.h", root / "usr/share/nixel/sdk/nixel.h")
        (root / "usr/share/nixel/sdk/nixel.h").chmod(0o644)
        shutil.copyfile("src/sdk/components.h", root / "usr/share/nixel/sdk/components.h")
        (root / "usr/share/nixel/sdk/components.h").chmod(0o644)
        shutil.copyfile("resources/timezones.json", root / "usr/share/time/timezones.json")
        (root / "usr/share/time/timezones.json").chmod(0o644)
        for asset in Path("resources/sdk").glob("*"):
            if asset.is_file():
                shutil.copyfile(asset, root / "usr/share/nixel/sdk" / asset.name)
                (root / "usr/share/nixel/sdk" / asset.name).chmod(0o644)

        files = [Path(name) for name in BUNDLED_FILES if Path(name).is_file()]
        files += [Path(name) for name in sorted(SBIN_FILES) if Path(name).is_file()]
        files += sorted(p for p in Path("resources").rglob("*")
                        if p.is_file() and p.suffix.lower() in {".mid", ".midi", ".wav", ".mp3"})
        names = set()
        for path in files:
            if len(path.name.encode()) >= 32 or any(c in path.name for c in '\n\r"\\'):
                raise ValueError(f"Unsupported filename: {path}")
            suffix = path.suffix.lower()
            folder = ("usr/sbin" if path.name in SBIN_FILES else
                      "usr/bin" if suffix == ".bin" else
                      "usr/share/games/doom" if suffix == ".wad" else
                      "usr/share/nixel/audio" if suffix in {".mid", ".midi", ".wav", ".mp3"} else
                      "etc" if suffix == ".cfg" else "usr/share/nixel/images")
            destination = f"{folder}/{path.name}"
            if destination.lower() in names:
                raise ValueError(f"Duplicate filename: {path}")
            names.add(destination.lower())
            shutil.copyfile(path, root / destination)
            (root / destination).chmod(0o755 if suffix == ".bin" else 0o644)
        if not nogui:
            (root / "usr/lib/nixel/wm.component").write_bytes(b"nixel-wm-v1\n")
            (root / "usr/lib/nixel/dm.component").write_bytes(b"nixel-dm-v1\n")
        (root / "etc/time.cfg").write_bytes(
            #struct.pack("<Iii128s", 0x31504e54, 1, 0, b"pool.ntp.org"))
            struct.pack("<Iii128s", 0x31504e54, 1, 0, b"ntp.nixelos.org"))
        (root / "etc/time.cfg").chmod(0o777)
        flags = Path("resources/flags")
        if flags.is_dir():
            flag_dir = root / "usr/share/nixel/flags"
            flag_dir.mkdir(parents=True, exist_ok=True)
            for flag in sorted(flags.glob("*.png")):
                shutil.copyfile(flag, flag_dir / flag.name)
                (flag_dir / flag.name).chmod(0o644)
        keymaps = Path("resources/keymaps")
        if keymaps.is_dir():
            keymap_dir = root / "usr/share/nixel/keymaps"
            keymap_dir.mkdir(parents=True, exist_ok=True)
            for keymap in sorted(keymaps.glob("*.kmap")):
                shutil.copyfile(keymap, keymap_dir / keymap.name)
                (keymap_dir / keymap.name).chmod(0o644)
        keymap_name = {"pt_BR": "pt-br", "el": "el", "ru": "ru", "ar": "ar", "fa": "fa"}.get(locale, "en-us")
        if (keymaps / (keymap_name + ".kmap")).is_file():
            (root / "etc/keymap").write_text(keymap_name)
            (root / "etc/keymap").chmod(0o644)
        if installer:
            payload = Path("os.img")
            if not payload.is_file():
                raise ValueError("os.img is required to build the installer image")
            target = root / "usr/share/nixel/install.img"
            shutil.copyfile(payload, target)
            target.chmod(0o644)
            (root / "etc/installer-mode").write_text("")
            database = root / "etc/accounts/database"
            database.write_bytes(account_database())
            database.chmod(0o600)
        (root / "etc/hostname").write_bytes(b"nixel\n")
        (root / "etc/os-release").write_bytes(b'NAME=NixelOS\nID=nixel\nPRETTY_NAME="NixelOS"\n')
        service_units = {
            "quark": ("Quark HTTP server", "/usr/sbin/qksrv.bin", "", "user", "always", 1),
            "qkftp": ("Quark FTP server", "/usr/sbin/qkftp.bin", "", "root", "no", 0),
            "telnetd": ("Telnet shell server", "/usr/sbin/telnetd.bin", "", "root", "no", 0),
        }
        for unit_name, (desc, exe, args, user, restart, enabled) in service_units.items():
            unit = root / "etc/services" / f"{unit_name}.service"
            unit.write_text(f"description={desc}\nexec={exe}\nargs={args}\n"
                            f"user={user}\nrestart={restart}\nenabled={enabled}\n")
            unit.chmod(0o644)
        (root / "var/log/quark.log").write_text("")
        #(root / "var/www/index.html").write_text("<!doctype html><title>NixelOS</title><h1>NixelOS</h1>\n")
        (root / "var/www/index.html").write_text('<html lang="en"><head><meta charset="utf-8"><title>NixelOS Default Page: It works</title><style>body { background-color: #f2f2f2; color: #333333; font-family: Arial, Helvetica, sans-serif; font-size: 14px; line-height: 1.5; margin: 0; padding: 20px; } .main_page { max-width: 900px; margin: 0 auto; background-color: #ffffff; border: 2px solid #005a9c; padding: 25px 35px; } .header { border-bottom: 2px solid #005a9c; padding-bottom: 15px; margin-bottom: 20px; } h1 { color: #005a9c; font-size: 26px; margin: 0 0 5px 0; } .tagline { font-weight: bold; color: #555555; margin: 0; } .columns { display: flex; gap: 30px; } .col { flex: 1; } .section-box { border: 1px solid #cccccc; background-color: #fafafa; padding: 15px; margin-bottom: 15px; } .section-box h2 { font-size: 15px; margin: 0 0 10px 0; color: #005a9c; border-bottom: 1px solid #dddddd; padding-bottom: 5px; } code, pre { font-family: "DejaVu Sans Mono", "Bitstream Vera Sans Mono", monospace; font-size: 12px; background-color: #eeeeee; padding: 2px 4px; border: 1px solid #dddddd; } pre { padding: 8px; overflow-x: auto; } ul { margin: 8px 0 0 0; padding-left: 20px; } li { margin-bottom: 6px; } .footer { margin-top: 25px; border-top: 1px solid #cccccc; padding-top: 10px; font-size: 11px; color: #777777; text-align: right; }</style></head><body><div class="main_page"><div class="header"><h1>NixelOS Default Page</h1><p class="tagline">It works!</p></div><p>This is the default welcome page used to test the correct operation of the NixelOS HTTP daemon after installation on systems.</p><div class="columns"><div class="col"><div class="section-box"><h2>Configuration Overview</h2><p>NixelOS\'s default web server document root directory layout is structured as follows:</p><ul><li><code>/var/www/index.html</code> - The default landing page.</li><li><code>/etc/quark.cfg</code> - Global daemon configuration.</li><li><code>/var/log/quark.log</code> - request log.</li><li><code>/var/log/httpd/error.log</code> - Server diagnostic log.</li></ul></div></div><div class="col"><div class="section-box"><h2>Replacing This File</h2><p>You should replace this file (located at <code>/var/www/index.html</code>) before continuing to operate your HTTP server.</p><p>If you are a normal user of this website and don\'t know what this page is about, this probably means the site is currently unavailable due to maintenance.</p></div></div></div><div class="footer">QuarkServe</div></div></body></html>')
        fs = work / "ext4.img"
        with fs.open("wb") as stream:
            stream.truncate(sectors * 512)
        entries = {}
        file_modes = {"etc/accounts/database": (0, 0o600)} if installer else {}
        for path in sorted(root.rglob("*")):
            name = path.relative_to(root).as_posix()
            entries[name] = inode_metadata(path, name, directories, file_modes)
        if missing:
            from tools.ext4_builder import build_ext4
            build_ext4(root, entries, fs, sectors)
        else:
            subprocess.run(["mke2fs", "-q", "-t", "ext4", "-F", "-b", "4096", "-I", "256",
                            "-N", "2048", "-m", "0", "-O", "none,extent,filetype,sparse_super,large_file",
                            "-E", "lazy_itable_init=0,root_owner=0:0", "-L", "NIXELOS",
                            "-d", str(root), str(fs)], check=True)
            commands = work / "metadata"
            # Normalize every inode's ownership independently of the build host.
            metadata = ["set_inode_field / mode 040755"]
            for name, (owner, mode) in entries.items():
                metadata += [f'set_inode_field "/{name}" uid {owner}',
                             f'set_inode_field "/{name}" gid {owner}',
                             f'set_inode_field "/{name}" mode 0{mode:o}']
            metadata += ["set_inode_field /lost+found uid 0", "set_inode_field /lost+found gid 0"]
            commands.write_bytes(("\n".join(metadata) + "\n").encode("utf-8"))
            subprocess.run(["debugfs", "-w", "-f", str(commands), str(fs)],
                           check=True, stdout=subprocess.DEVNULL)
        disk[FILESYSTEM_LBA * 512:] = fs.read_bytes()
    Path(output).write_bytes(disk)
    print(f"[SUCCESS] Wrote bootable ext4 disk to {output}")


if __name__ == "__main__":
    try:
        import argparse
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument("output", nargs="?", default="disk.img")
        parser.add_argument("-nogui", "--nogui", action="store_true",
                            help="omit WM and DM component manifests")
        parser.add_argument("--installer", action="store_true",
                            help="build an installer image with the os.img payload")
        parser.add_argument("--size-mb", type=int,
                            help="image size in MiB (default 50, or 128 for installer)")
        parser.add_argument("--locale", default="en")
        args = parser.parse_args()
        main(args.output, nogui=args.nogui, installer=args.installer,
             size_mb=args.size_mb, locale=args.locale)
    except (OSError, RuntimeError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"Image creation failed: {error}")
