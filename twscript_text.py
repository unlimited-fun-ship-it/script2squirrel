#!/usr/bin/env python3
"""Text-script emitter and condition/token transformer for the shared IR."""
from __future__ import annotations

import re
from dataclasses import dataclass, field

from twscript_ir import Block, Command, Condition, Line


@dataclass
class TransformResult:
    hidden_mapped: int = 0
    hidden_reversed: int = 0
    lossy: list[str] = field(default_factory=list)


def _replace_token(text: str, pattern: str, replacement: str) -> tuple[str, int]:
    new, n = re.subn(pattern, replacement, text, flags=re.I)
    return new, n


def rewrite_condition_text(text: str, source: str, target: str, hidden: set[str],
                           result: TransformResult) -> str:
    # RR -> REX: RR's HasResource also matches hidden resources.
    if source == "rr-text" and target in ("rex-text", "rex-squirrel", "m2ex-squirrel", "lua"):
        def repl(m: re.Match[str]) -> str:
            name = m.group(3)
            if name.casefold() in hidden:
                result.hidden_mapped += 1
                return f"{m.group(1)}HasHiddenResource{m.group(2)}{name}"
            return m.group(0)
        text = re.sub(r"(^|[\s(])HasResource([ \t]+)([A-Za-z0-9_.-]+)",
                      lambda m: repl(m), text, flags=re.I)
    # REX -> RR: RR has a single HasResource that covers hidden resources.
    if source in ("rex-text", "rex-squirrel") and target == "rr-text":
        new, n = _replace_token(text, r"\bHasHiddenResource\b", "HasResource")
        if n:
            result.hidden_reversed += n
            text = new
    return text


def transform_conditions(root: Block, source: str, target: str, hidden: set[str],
                         result: TransformResult) -> None:
    def visit(block: Block) -> None:
        for cond in block.conditions:
            cond.text = rewrite_condition_text(cond.text, source, target, hidden, result)
        if block.header and block.kind in ("if", "while", "for"):
            block.header = rewrite_condition_text(block.header, source, target, hidden, result)
        for child in block.commands:
            if isinstance(child, Block):
                visit(child)
        if block.else_block is not None:
            visit(block.else_block)
    visit(root)


def emit_text(root: Block, profile_id: str) -> str:
    """Emit a normalized text-script representation from the IR."""
    out: list[str] = []
    has_wrapper = root.line.number != 0 and root.line.text.strip().lower() == "script"
    if has_wrapper:
        out.append("script")
    for child in root.commands:
        _emit_node(child, "", out)
    if has_wrapper:
        out.append("end_script")
    return "\n".join(out) + "\n"


def _emit_condition_lines(block: Block, indent: str, out: list[str]) -> None:
    first_is_header = block.kind in ("if", "while", "for") and bool(block.header)
    for index, cond in enumerate(block.conditions):
        if first_is_header and index == 0 and cond.text.strip() == block.header.strip():
            continue
        out.append(indent + cond.text.strip())


def _emit_node(node, indent: str, out: list[str]) -> None:
    if isinstance(node, Command):
        out.append(indent + node.line.text.strip())
        if node.block:
            out.append(indent + "{")
            for line in node.block:
                out.append(indent + "    " + line.text.strip())
            out.append(indent + "}")
        return
    block: Block = node
    if block.kind == "monitor":
        opener = "monitor_event " + block.header if block.header else "monitor_conditions"
    elif block.kind == "if":
        opener = ("if_not " if block.negated else "if ") + block.header
    elif block.kind == "while":
        if block.holding:
            opener = "holding_while " + block.header
        else:
            opener = ("while_not " if block.negated else "while ") + block.header
    elif block.kind == "for":
        opener = "for_each " + block.for_header
    else:
        raise ValueError(f"cannot emit block kind {block.kind!r}")
    out.append(indent + opener.strip())
    _emit_condition_lines(block, indent + "    ", out)
    for child in block.commands:
        _emit_node(child, indent + "    ", out)
    if block.kind == "if" and block.else_block is not None:
        out.append(indent + "else")
        for child in block.else_block.commands:
            _emit_node(child, indent + "    ", out)
    end = {
        "monitor": "end_monitor",
        "if": "end_if",
        "while": "end_while",
        "for": "end_for",
    }[block.kind]
    out.append(indent + end)


def count_ir(root: Block) -> dict[str, int]:
    counts = {"monitors": 0, "conditions": 0, "commands": 0}

    def visit(block: Block) -> None:
        counts["conditions"] += len(block.conditions)
        for child in block.commands:
            if isinstance(child, Block):
                if child.kind == "monitor":
                    counts["monitors"] += 1
                visit(child)
            else:
                counts["commands"] += 1
        if block.else_block is not None:
            visit(block.else_block)

    visit(root)
    return counts
