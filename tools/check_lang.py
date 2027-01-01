"""Checks the translations in res/SKSE/Plugins/CrimsonBooks/lang against the texts the code shows.

The English texts are the keys: the menu's (Menu.cpp, Compatibility.cpp), what the key hints say (Reader.cpp: UpdateHints) and what is wrong
with the pages (Pages.cpp). Reports texts missing from a language file, texts the code no longer uses, lost {} and
characters that don't belong there.
usage: python check_lang.py"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
LANG_DIR = ROOT / "res" / "SKSE" / "Plugins" / "CrimsonBooks" / "lang"
LITERAL = r'"(?:[^"\\]|\\.)*"'


def code_keys() -> list[str]:
    keys = []

    def add(literals):
        for literal in literals:
            text = json.loads(literal)
            if text and text not in keys:
                keys.append(text)

    menu = re.sub(r"//[^\n]*", "", (SRC / "Menu.cpp").read_text(encoding="utf-8"))
    add(re.findall(rf"\b(?:T|Id|Hint|Heading|Slider)\(({LITERAL})", menu))
    add(re.findall(rf"k(?:Mods)?Page = ({LITERAL})", menu))
    mods = (SRC / "Compatibility.cpp").read_text(encoding="utf-8")
    add(re.findall(rf"mod\.note = (?:[^;\"]*\? )?({LITERAL})", mods))
    add(re.findall(rf"constexpr auto k\w+ = ({LITERAL})", mods))
    add(re.findall(rf"mod\.note = [^;\"]*{LITERAL} : ({LITERAL})", mods))
    add(re.findall(rf"State::k(?:Missing|None)[^;{{}}\"]*, ({LITERAL})", mods))
    add(re.findall(rf"Works\([^;{{}}\"]*, ({LITERAL})", mods))
    add(re.findall(rf"kMissing,\s*({LITERAL})", mods))
    add(re.findall(rf"kGlyphHint = ({LITERAL})", menu))
    add(re.findall(rf"\bSlider\({LITERAL}[^;]*?{LITERAL}, ({LITERAL})\);", menu))  # a slider's own hint
    hints = re.search(r"void UpdateHints\(.*?Hints::Set\(hints\);.*?Hints::Set\(hints\);", (SRC / "Reader.cpp").read_text(encoding="utf-8"), re.S).group(0)
    for line in hints.splitlines():
        if "add({" in line:
            add(re.findall(LITERAL, line.split("}, ", 1)[1] if "Mouse" not in line else line))
    add(re.findall(rf"\.more = ({LITERAL})", hints))
    add(['"Mouse"'])
    add(re.findall(rf"shared\.problem = ({LITERAL})", (SRC / "Pages.cpp").read_text(encoding="utf-8")))
    return [key for key in keys if key != "Wheel"]


def main():
    keys = code_keys()
    languages = re.findall(r'^\s*\{ "(\w+)", "', (SRC / "Lang.cpp").read_text(encoding="utf-8"), re.M)[1:]
    problems = []
    for language in languages:
        path = LANG_DIR / f"{language}.json"
        if not path.exists():
            problems.append(f"{language}: no file")
            continue
        table = json.loads(path.read_text(encoding="utf-8"))
        problems += [f"{language}: missing {key!r}" for key in keys if not table.get(key)]
        problems += [f"{language}: not used {key!r}" for key in table if key not in keys]
        for key, text in table.items():
            if text.count("{}") != key.count("{}") or text != text.strip() or "\ufffd" in text or "###" in text:
                problems.append(f"{language}: wrong {text!r}")
            if key.count("\\") != text.count("\\"):
                problems.append(f"{language}: another path {text!r}")
            if key in ("Settings", "Compatibility") and "/" in text:
                problems.append(f"{language}: a page's name can't have a '/': {text!r}")
    print("\n".join(problems + [f"{len(keys)} texts, {len(languages)} languages, {len(problems)} problems"]))
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
