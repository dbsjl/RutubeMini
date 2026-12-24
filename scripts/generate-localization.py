#!/usr/bin/env python3
import argparse
import json
import re
from pathlib import Path

ICONS = {
    "cross": 0xE000, "circle": 0xE001, "square": 0xE002, "triangle": 0xE003,
    "up": 0xE010, "down": 0xE011, "left": 0xE012, "right": 0xE013,
    "up_down": 0xE014, "left_right": 0xE015, "dpad": 0xE016,
    "l": 0xE020, "r": 0xE021, "start": 0xE022, "select": 0xE023,
}

def expand_icons(value, key):
    def replace(match):
        name = match.group(1)
        if name not in ICONS:
            raise SystemExit(f"Unknown icon {{icon_{name}}} in {{key}}")
        return chr(ICONS[name])
    return re.sub(r"\\{icon_([a-z_]+)\\}", replace, value)

def cpp_string(value):
    return json.dumps(value, ensure_ascii=False)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--zh-hans", required=True, type=Path)
    parser.add_argument("--en-us", required=True, type=Path)
    parser.add_argument("--ru-ru", required=True, type=Path)
    parser.add_argument("--output-dir", required=True, type=Path)
    args = parser.parse_args()
    catalogs = {
        "zh-Hans": json.loads(args.zh_hans.read_text(encoding="utf-8")),
        "en-US": json.loads(args.en_us.read_text(encoding="utf-8")),
        "ru-RU": json.loads(args.ru_ru.read_text(encoding="utf-8")),
    }
    keys = sorted(catalogs["zh-Hans"])
    if any(keys != sorted(catalog) for catalog in catalogs.values()):
        raise SystemExit("Localization catalogs must contain the same keys")
    for key in keys:
        if not re.fullmatch(r"[a-z][a-z0-9_]*", key):
            raise SystemExit(f"Invalid localization key: {{key}}")
        values = [catalog[key] for catalog in catalogs.values()]
        if not all(isinstance(value, str) for value in values):
            raise SystemExit(f"Localization values must be strings: {{key}}")
        placeholders = [sorted(re.findall(r"\\{((?!icon_)[a-z][a-z0-9_]*)\\}", value))
                        for value in values]
        if placeholders[0] != placeholders[1] or placeholders[0] != placeholders[2]:
            raise SystemExit(f"Placeholder mismatch: {{key}}")
        for catalog in catalogs.values():
            catalog[key] = expand_icons(catalog[key], key)
    args.output_dir.mkdir(parents=True, exist_ok=True)
    header = ["#pragma once", "#include <cstddef>", "#include <cstdint>", "",
              "namespace pspapp {", "enum class TextId : std::uint16_t {"]
    header.extend(f"    {{key}}," for key in keys)
    header.extend(["    Count", "};", "",
                   "extern const char* const kTranslationsZhHans[];",
                   "extern const char* const kTranslationsEnUs[];",
                   "extern const char* const kTranslationsRuRu[];",
                   "} // namespace pspapp", ""])
    (args.output_dir / "localization.generated.hpp").write_text("\\n".join(header), encoding="utf-8")
    source = ['#include "localization.generated.hpp"', "", "namespace pspapp {"]
    for locale, symbol in (("zh-Hans", "ZhHans"), ("en-US", "EnUs"), ("ru-RU", "RuRu")):
        source.append(f"const char* const kTranslations{{symbol}}[] = {{")
        source.extend(f"    {{cpp_string(catalogs[locale][key])}}," for key in keys)
        source.append("};")
        source.append("")
    source.extend(["} // namespace pspapp", ""])
    (args.output_dir / "localization.generated.cpp").write_text("\\n".join(source), encoding="utf-8")

if __name__ == "__main__":
    main()
