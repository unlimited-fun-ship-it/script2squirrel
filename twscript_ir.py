#!/usr/bin/env python3
"""Shared script IR for format profiles.

The parser and all emitters operate on these types. Format-specific profiles
provide token names and condition heads, but the tree shape is common.
"""
from dataclasses import dataclass, field
from typing import Optional

@dataclass
class Line:
    number: int
    text: str          # code text with comments stripped
    comment: str = ""  # original ; comment (for output notes)
    file: str = ""     # source file path (include_script expands other files)


@dataclass
class Command:
    line: Line
    name: str
    args: str
    block: list[Line] = field(default_factory=list)


@dataclass
class Condition:
    line: Line
    text: str


@dataclass
class Block:
    kind: str            # script/monitor/while/if
    line: Line
    header: str = ""     # monitor_event: event name + first condition; if/while: condition text
    conditions: list[Condition] = field(default_factory=list)
    commands: list = field(default_factory=list)   # Command or Block
    negated: bool = False
    holding: bool = False      # holding_while: run all iterations in one tick
    for_header: str = ""       # for_each: raw header text (iterator/scope/identifier)
    else_block: Optional["Block"] = None


class ParseError(Exception):
    pass


