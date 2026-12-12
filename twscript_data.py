#!/usr/bin/env python3
"""Data-context loaders for data-aware script conversions."""
from __future__ import annotations

import os
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Iterable


@dataclass
class DataContext:
    hidden_resources: set[str] = field(default_factory=set)
    sources: list[str] = field(default_factory=list)


def _lower(value: str) -> str:
    return value.strip().casefold()


def load_edb_hidden(path: str | os.PathLike[str]) -> set[str]:
    hidden: set[str] = set()
    with open(path, encoding="utf-8", errors="replace") as fh:
        for raw in fh:
            line = raw.split(";", 1)[0]
            words = line.split()
            if len(words) >= 2 and words[0].casefold() == "hidden_resources":
                for word in words[1:]:
                    name = word.strip().rstrip(",").casefold()
                    if name:
                        hidden.add(name)
    return hidden


def _strip_semicolon_comments(text: str) -> str:
    out: list[str] = []
    quote = ""
    i = 0
    while i < len(text):
        ch = text[i]
        if quote:
            out.append(ch)
            if ch == "\\" and i + 1 < len(text):
                i += 1
                out.append(text[i])
            elif ch == quote:
                quote = ""
            i += 1
            continue
        if ch in ('"', "'"):
            quote = ch
            out.append(ch)
        elif ch == ";":
            while i + 1 < len(text) and text[i + 1] != "\n":
                i += 1
            if i + 1 < len(text):
                out.append("\n")
        else:
            out.append(ch)
        i += 1
    return "".join(out)


def _matching_brace(text: str, start: int) -> int | None:
    depth = 0
    quote = ""
    i = start
    while i < len(text):
        ch = text[i]
        if quote:
            if ch == "\\":
                i += 1
            elif ch == quote:
                quote = ""
        elif ch in ('"', "'"):
            quote = ch
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    return None


def load_sm_resources_hidden(path: str | os.PathLike[str]) -> set[str]:
    text = _strip_semicolon_comments(Path(path).read_text(encoding="utf-8", errors="replace"))
    hidden: set[str] = set()
    for match in re.finditer(r'"([A-Za-z0-9_.-]+)"\s*:\s*\{', text):
        close = _matching_brace(text, match.end() - 1)
        if close is None:
            continue
        body = text[match.end() - 1:close + 1]
        if re.search(r'"subtype"\s*:\s*"hidden"', body, re.I):
            hidden.add(match.group(1).casefold())
    return hidden


def load_data_context(edb: str | None = None, resources: str | None = None,
                      data_dir: str | None = None) -> DataContext:
    ctx = DataContext()
    if data_dir:
        base = Path(data_dir)
        edb = edb or (str(base / "export_descr_buildings.txt") if (base / "export_descr_buildings.txt").is_file() else None)
        resources = resources or (str(base / "descr_sm_resources.txt") if (base / "descr_sm_resources.txt").is_file() else None)
    for kind, path, loader in (
        ("edb", edb, load_edb_hidden),
        ("sm_resources", resources, load_sm_resources_hidden),
    ):
        if not path:
            continue
        values = loader(path)
        if values:
            ctx.hidden_resources.update(values)
            ctx.sources.append(f"{kind}:{path}")
    return ctx
