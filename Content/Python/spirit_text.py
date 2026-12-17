"""Language preference and bilingual text for Spirit Manager."""

from pathlib import Path

import unreal


_preference = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))
_preference = _preference / "SpiritManager" / "language.txt"
try:
    _english = _preference.read_text(encoding="ascii").strip() == "en"
except (OSError, UnicodeError):
    _english = False


def translate(chinese, english):
    return english if _english else chinese


def toggle_language():
    global _english
    _english = not _english
    try:
        _preference.parent.mkdir(parents=True, exist_ok=True)
        _preference.write_text("en" if _english else "zh", encoding="ascii")
    except OSError as error:
        unreal.log_warning(f"Spirit Manager language preference: {error}")


class Message:
    def __init__(self, chinese, english, **values):
        self.chinese = chinese
        self.english = english
        self.values = values

    def __str__(self):
        return translate(self.chinese, self.english).format_map(self.values)
