#!/usr/bin/env python3

import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def fnv1a(text: str) -> int:
    value = 2166136261
    for byte in text.encode("utf-8"):
        value ^= byte
        value = (value * 16777619) & 0xFFFFFFFF
    return value


def c_string(text: str) -> str:
    out = ['"']
    for ch in text:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\t":
            out.append("\\t")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def parse_catalog(path: pathlib.Path) -> dict:
    entries = {}
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            raise SystemExit(f"{path}:{number}: expected id=text")
        key, value = line.split("=", 1)
        key, value = key.strip(), value.strip()
        if not key:
            raise SystemExit(f"{path}:{number}: empty id")
        if key in entries:
            raise SystemExit(f"{path}:{number}: duplicate id: {key}")
        entries[key] = value
    return entries


def macro_name(identifier: str) -> str:
    name = "TR_" + "".join(ch.upper() if ch.isalnum() else "_" for ch in identifier)
    while "__" in name:
        name = name.replace("__", "_")
    return name


def lookup_function(name: str, entries: dict) -> list:
    lines = [f"static const char* {name}(const char* id) {{"]
    if not entries:
        lines += ["    (void)id;", "    return 0;", "}"]
        return lines
    groups = {}
    for key, value in entries.items():
        groups.setdefault(fnv1a(key), []).append((key, value))
    lines.append("    switch (i18n_hash(id)) {")
    for hashed in sorted(groups):
        group = groups[hashed]
        if len(group) == 1:
            _, value = group[0]
            lines.append(f"    case 0x{hashed:08x}u: return {c_string(value)};")
        else:
            lines.append(f"    case 0x{hashed:08x}u:")
            for key, value in group:
                lines.append(f"        if (i18n_equal(id, {c_string(key)})) "
                             f"return {c_string(value)};")
            lines.append("        return 0;")
    lines.append("    default: return 0;")
    lines.append("    }")
    lines.append("}")
    return lines


def build_ids(entries: dict) -> str:
    lines = [
        "#ifndef NIXEL_I18N_IDS_H",
        "#define NIXEL_I18N_IDS_H",
        "",
    ]
    macros = {}
    for identifier in sorted(entries):
        macro = macro_name(identifier)
        if macro in macros:
            raise SystemExit(
                f"error: ids {macros[macro]!r} and {identifier!r} share macro {macro}")
        macros[macro] = identifier
        lines.append(f"#define {macro} {c_string(identifier)}")
    lines += ["", "#endif", ""]
    return "\n".join(lines)


def table_name(locale: str) -> str:
    return "i18n_lookup_" + re.sub(r"[^A-Za-z0-9_]", "_", locale).lower()


def build_tables(locales, default_name: str) -> str:
    names = [name for name, _ in locales]
    default_index = names.index(default_name) if default_name in names else 0
    lines = [
        "#ifndef NIXEL_LOCALE_DATA_H",
        "#define NIXEL_LOCALE_DATA_H",
        "",
        "typedef struct { const char* name; const char* (*lookup)(const char*); } i18n_locale_t;",
        "",
    ]
    for name, entries in locales:
        lines += lookup_function(table_name(name), entries)
        lines.append("")
    lines.append("static const i18n_locale_t i18n_locales[] = {")
    for name, _ in locales:
        lines.append(f'    {{"{name}", {table_name(name)}}},')
    lines.append("};")
    lines.append("")
    lines.append(f"#define I18N_LOCALE_COUNT {len(locales)}")
    lines.append(f"#define I18N_DEFAULT_INDEX {default_index}")
    lines += ["", "#endif", ""]
    return "\n".join(lines)


def write_if_changed(path: pathlib.Path, text: str) -> None:
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8")
        print(f"wrote {path}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--locale", default="en", help="default locale")
    parser.add_argument("--dir", default="resources/locale")
    parser.add_argument("--output", required=True, help="generated lookup header")
    parser.add_argument("--ids-output", default="src/include/i18n_ids.h")
    args = parser.parse_args()

    locale_dir = pathlib.Path(args.dir)
    english_path = locale_dir / "en.lang"
    if not english_path.is_file():
        raise SystemExit(f"error: {english_path} is required")
    english = parse_catalog(english_path)

    locales = [("en", english)]
    for path in sorted(locale_dir.glob("*.lang")):
        if path.stem == "en":
            continue
        entries = parse_catalog(path)
        unknown = sorted(set(entries) - set(english))
        if unknown:
            raise SystemExit(
                f"error: {path} has ids missing from en.lang: " + ", ".join(unknown))
        locales.append((path.stem, entries))

    write_if_changed(pathlib.Path(args.ids_output), build_ids(english))
    write_if_changed(pathlib.Path(args.output),
                     build_tables(locales, args.locale))
    print(f"default {args.locale}; " +
          ", ".join(f"{name}:{len(entries)}" for name, entries in locales))
    return 0


if __name__ == "__main__":
    sys.exit(main())
