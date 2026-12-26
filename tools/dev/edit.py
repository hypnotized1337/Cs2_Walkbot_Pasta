"""Small helpers for scripted source edits: every match must be unique, and a file keeps its own line endings.

    import sys; sys.path.insert(0, "tools/dev")
    from edit import edit, cut, drop_lines
"""


def _read(path):
    with open(path, encoding="utf-8", newline="") as file:
        raw = file.read()
    return raw.replace("\r\n", "\n"), "\r\n" in raw


def _write(path, text, crlf):
    with open(path, "w", encoding="utf-8", newline="") as file:
        file.write(text.replace("\n", "\r\n") if crlf else text)


def edit(path, pairs):
    """Replaces each (old, new). Nothing is written unless every `old` occurs exactly once."""
    text, crlf = _read(path)
    for old, new in pairs:
        if text.count(old) != 1:
            raise ValueError(f"{path}: {text.count(old)} matches for {old[:90]!r}")
        text = text.replace(old, new)
    _write(path, text, crlf)


def cut(path, start, end, new=""):
    """Replaces everything from `start` up to, not including, the next `end`."""
    text, crlf = _read(path)
    if text.count(start) != 1:
        raise ValueError(f"{path}: {text.count(start)} matches for {start[:90]!r}")
    begin = text.index(start)
    _write(path, text[:begin] + new + text[text.index(end, begin + len(start)):], crlf)


def drop_lines(path, *keys):
    """Removes every line that contains one of the keys; each key must be found."""
    text, crlf = _read(path)
    lines = text.splitlines(True)
    for key in keys:
        if not any(key in line for line in lines):
            raise ValueError(f"{path}: no line with {key!r}")
    _write(path, "".join(line for line in lines if not any(key in line for key in keys)), crlf)
