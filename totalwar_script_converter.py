#!/usr/bin/env python3
"""campaign text script -> Squirrel converter (standalone, engine-independent).

Parses the classic Rome: Total War / REX campaign script language and emits an
equivalent Squirrel plugin module. Structure is preserved exactly; semantics are
mapped through a small compatibility table and everything unmapped is emitted
through a documented shim that logs at runtime (so a script still loads and the
gaps are visible in the report) instead of being silently dropped.

This tool does not depend on REX or M2EX sources: the output targets any Squirrel
host that provides campaign_script_compat.nut (included).
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys
import urllib.request
from dataclasses import dataclass, field
from typing import Optional

VERSION = "0.8.0"
RELEASES_LATEST_URL = "https://api.github.com/repos/unlimited-fun-ship-it/totalwar-script-converter/releases/latest"
RELEASES_PAGE_URL = "https://github.com/unlimited-fun-ship-it/totalwar-script-converter/releases/latest"


def _version_tuple(version: str) -> tuple[int, int, int]:
    numbers = []
    for part in version.lstrip("v").replace("-", ".").split("."):
        digits = "".join(c for c in part if c.isdigit())
        if digits:
            numbers.append(int(digits))
        if len(numbers) == 3:
            break
    while len(numbers) < 3:
        numbers.append(0)
    return numbers[0], numbers[1], numbers[2]


def check_updates() -> str:
    try:
        request = urllib.request.Request(RELEASES_LATEST_URL, headers={
            "User-Agent": "totalwar-script-converter/" + VERSION,
            "Accept": "application/vnd.github+json",
        })
        with urllib.request.urlopen(request, timeout=8) as response:
            data = json.load(response)
        latest = str(data.get("tag_name", "")).strip()
        if not latest:
            return "update check failed: release JSON did not contain tag_name"
        if _version_tuple(latest) > _version_tuple(VERSION):
            return f"update available: {latest} (you have {VERSION}) - {RELEASES_PAGE_URL}"
        return f"up to date: {VERSION} (latest {latest})"
    except Exception as exc:  # noqa: BLE001 - report any network/parse problem
        return f"update check failed: {exc}"


# ---------------------------------------------------------------------------
# Parsing
# ---------------------------------------------------------------------------

BLOCK_ENDS = {
    "end_script": "script",
    "end_monitor": "monitor",
    "end_while": "while",
    "end_if": "if",
    "end_for": "for",
}

OPENERS = {
    "script": "script",
    "monitor_event": "monitor",
    "monitor_conditions": "monitor",
    "while": "while",
    "while_not": "while",
    "holding_while": "while",
    "if": "if",
    "if_not": "if",
    "for_each": "for",
}

# commands that take a { ... } block on the following lines
BLOCK_COMMANDS = {
    "spawn_army", "spawn_character", "spawn_character_child", "historic_event",
    "create_unit", "move", "reposition_character", "set_event_counter",
    "spawn_battle", "capture_settlement", "create_mission",
}


from twscript_ir import Line, Command, Condition, Block, ParseError


def strip_comment(raw: str) -> tuple[str, str]:
    in_str = False
    out = []
    i = 0
    while i < len(raw):
        c = raw[i]
        if c == '"':
            in_str = not in_str
            out.append(c)
        elif c == ";" and not in_str:
            return "".join(out).strip(), raw[i + 1:].strip()
        else:
            out.append(c)
        i += 1
    return "".join(out).strip(), ""


def read_lines(path: str) -> list[Line]:
    lines: list[Line] = []
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for n, raw in enumerate(fh, 1):
            code, comment = strip_comment(raw.rstrip("\n"))
            if code:
                lines.append(Line(n, code, comment, path))
    return lines


def tokenize(line: str) -> list[str]:
    # approximate tokenizer: commands/conditions are whitespace separated except quoted strings
    return re.findall(r'"(?:\\.|[^"])*"|\S+', line)


class Parser:
    def __init__(self, lines: list[Line], condition_heads: set[str] | None = None):
        self.lines = lines
        self.pos = 0
        self.warnings: list[str] = []
        self.condition_heads = condition_heads if condition_heads is not None else CONDITION_HEADS

    def peek(self) -> Optional[Line]:
        return self.lines[self.pos] if self.pos < len(self.lines) else None

    def take(self) -> Line:
        line = self.lines[self.pos]
        self.pos += 1
        return line

    def parse(self) -> Block:
        root = Block("script", Line(0, "script"))
        first = self.peek()
        if first is not None and tokenize(first.text)[0] == "script":
            root.line = self.take()
        kind = self._parse_into(root, {"script"})
        if kind is not None and kind != "end_script":
            raise ParseError(f"line {root.line.number}: script closed by {kind}")
        if self.peek() is not None:
            raise ParseError(f"line {self.peek().number}: text after end_script")
        return root

    def _parse_into(self, block: Block, accept: set[str]) -> Optional[str]:
        while True:
            line = self.peek()
            if line is None:
                if block.kind != "script":
                    raise ParseError(f"unterminated {block.kind} block started at line {block.line.number}")
                return None
            words = tokenize(line.text)
            head = words[0]

            if head in BLOCK_ENDS:
                self.take()
                return head
            if head == "else":
                return "else"

            if head in OPENERS and head != "script":
                self.take()
                child = Block(OPENERS[head], line, negated=(head in ("if_not", "while_not")),
                              holding=(head == "holding_while"))
                if head == "for_each":
                    child.for_header = line.text[len(head):].strip()
                elif head in ("monitor_event", "monitor_conditions"):
                    if head == "monitor_event":
                        if len(words) < 2:
                            raise ParseError(f"line {line.number}: monitor_event without an event name")
                        child.header = words[1]
                        rest = line.text[len("monitor_event"):].strip()[len(words[1]):].strip()
                        if rest:
                            child.conditions.append(Condition(line, rest))
                    else:
                        rest = line.text[len("monitor_conditions"):].strip()
                        if rest:
                            child.conditions.append(Condition(line, rest))
                else:
                    child.header = line.text[len(head):].strip()
                    if child.header:
                        child.conditions.append(Condition(line, child.header))
                end = self._parse_into(child, set())
                if end == "else":
                    if child.kind != "if":
                        raise ParseError(f"line {line.number}: else outside if block")
                    else_line = self.take()
                    else_block = Block("else", else_line)
                    child.else_block = else_block
                    end = self._parse_into(else_block, set())
                if end not in BLOCK_ENDS:
                    raise ParseError(f"line {line.number}: {block.kind} block closed by {end}")
                expected = "monitor" if child.kind == "monitor" else child.kind
                if BLOCK_ENDS[end] != expected:
                    raise ParseError(f"line {line.number}: {child.kind} block closed by {end}")
                block.commands.append(child)
                continue

            if head in OPENERS:
                raise ParseError(f"line {line.number}: nested 'script' is not valid")

            # condition line inside a monitor/if/while header?
            if block.kind in ("monitor", "if", "while") and self._looks_like_condition(line.text):
                self.take()
                block.conditions.append(Condition(line, line.text))
                continue

            # plain command
            self.take()
            name, args = self._split_command(line.text)
            cmd = Command(line, name, args)
            # optional braced block
            nxt = self.peek()
            if nxt is not None and nxt.text.startswith("{"):
                cmd.block = self._read_brace_block()
            block.commands.append(cmd)

    def _looks_like_condition(self, text: str) -> bool:
        first = tokenize(text)[0].lower()
        return first in ("and", "or", "not") or first in self.condition_heads

    def _split_command(self, text: str) -> tuple[str, str]:
        words = tokenize(text)
        return words[0], text[len(words[0]):].strip()

    def _read_brace_block(self) -> list[Line]:
        depth = 0
        out: list[Line] = []
        while True:
            line = self.peek()
            if line is None:
                raise ParseError("unterminated { ... } block")
            self.take()
            depth += line.text.count("{") - line.text.count("}")
            if depth == 1 and line.text.strip() == "{":
                continue
            if depth == 0:
                inner = line.text.strip()
                if inner and inner != "}":
                    out.append(Line(line.number, inner))
                break
            out.append(line)
        return out


# Known condition heads (first token) that should be treated as condition text,
# not as commands, inside monitor/if/while bodies.
from twscript_profile import BASE_CONDITION_HEADS as CONDITION_HEADS


MAX_INCLUDE_DEPTH = 8


def _resolve_ci(path: str) -> str | None:
    path = os.path.abspath(path)
    if os.path.exists(path):
        return path
    parent, name = os.path.split(path)
    if not name:
        return None
    resolved_parent = _resolve_ci(parent)
    if resolved_parent is None:
        return None
    try:
        entries = os.listdir(resolved_parent)
    except OSError:
        return None
    match = next((entry for entry in entries if entry.casefold() == name.casefold()), None)
    return os.path.join(resolved_parent, match) if match is not None else None


def _case_insensitive_path(path: str) -> str | None:
    """Resolve a path component-by-component, ignoring case (Windows-authored scripts)."""
    resolved = _resolve_ci(path)
    return resolved if resolved is not None and os.path.isfile(resolved) else None

def expand_includes(lines: list[Line], base_dir: str, included: list[str], depth: int = 0) -> list[Line]:
    """Inline include_script files (paths relative to the including file).

    RR include_script files normally contain bare commands; a full script ... end_script
    wrapper is tolerated and stripped so the result parses as inline commands.
    """
    if depth > MAX_INCLUDE_DEPTH:
        raise ParseError(f"include_script depth exceeded ({MAX_INCLUDE_DEPTH})")
    out: list[Line] = []
    for line in lines:
        words = tokenize(line.text)
        if words and words[0].lower() == "include_script":
            raw_path = line.text[len("include_script"):].strip().strip('"')
            if not raw_path:
                raise ParseError(f"line {line.number}: include_script without a path")
            child_path = os.path.normpath(os.path.join(base_dir, raw_path.replace("\\", "/")))
            if not os.path.isfile(child_path):
                resolved = _case_insensitive_path(child_path)
                if resolved is None:
                    raise ParseError(f"line {line.number}: include_script file not found: {raw_path}")
                child_path = resolved
            included.append(os.path.relpath(child_path, base_dir).replace(os.sep, "/"))
            child_lines = read_lines(child_path)
            # Tolerate a complete script block in the included file.
            if child_lines and tokenize(child_lines[0].text)[0].lower() == "script":
                child_lines = child_lines[1:]
            if child_lines and tokenize(child_lines[-1].text)[0].lower() == "end_script":
                child_lines = child_lines[:-1]
            out.extend(expand_includes(child_lines, os.path.dirname(child_path), included, depth + 1))
        else:
            out.append(line)
    return out


def parse_file(path: str, condition_heads: set[str] | None = None) -> tuple[Block, list[Line], list[str]]:
    included: list[str] = []
    raw_lines = read_lines(path)
    lines = expand_includes(raw_lines, os.path.dirname(os.path.abspath(path)), included)
    if not lines:
        raise ParseError("empty script")
    parser = Parser(lines, condition_heads=condition_heads)
    return parser.parse(), lines, included


# ---------------------------------------------------------------------------
# Optional optimization pass (AST-level, semantics-preserving)
# ---------------------------------------------------------------------------

def _is_terminal_command(cmd: "Command") -> bool:
    return cmd.name.lower() in ("terminate_monitor", "terminate_script", "break", "return")


def optimize_block(block: Block, stats: dict) -> None:
    """Small, conservative optimizations for generated scripts.

    - drop statements that directly follow terminate_monitor / terminate_script /
      return / break in the same block (they can never execute);
    - remove monitors whose body became empty (they have no observable effect);
    - inline an if/if_not with no conditions (always true / always false);
    - drop a redundant trailing bare `return` in a monitor body.
    """
    kept = []
    terminated = False
    for node in block.commands:
        if terminated:
            stats["dead_statements"] += 1
            continue
        if isinstance(node, Command):
            kept.append(node)
            if _is_terminal_command(node):
                terminated = True
            continue
        assert isinstance(node, Block)
        optimize_block(node, stats)
        if node.kind == "monitor" and not node.commands:
            stats["empty_monitors"] += 1
            continue
        if node.kind == "if" and not node.conditions:
            stats["constant_ifs"] += 1
            if node.negated:
                continue  # if_not with no conditions is always false
            for sub in node.commands:
                kept.append(sub)
            if node.commands and isinstance(node.commands[-1], Command) and _is_terminal_command(node.commands[-1]):
                terminated = True
            continue
        kept.append(node)
    block.commands = kept
    if block.kind == "monitor" and block.commands:
        last = block.commands[-1]
        if isinstance(last, Command) and last.name.lower() == "return":
            block.commands.pop()
            stats["trailing_returns"] += 1


def new_optimization_stats() -> dict:
    return {"dead_statements": 0, "empty_monitors": 0, "constant_ifs": 0, "trailing_returns": 0,
            "unused_counters": 0, "merged_monitors": 0}


# -- aggressive level -------------------------------------------------------

_UNSAFE_FOR_MERGE = {"terminate_monitor", "terminate_script", "return", "break", "goto", "set_label"}


def _contains_unsafe_for_merge(block: Block) -> bool:
    for node in block.commands:
        if isinstance(node, Command):
            if node.name.lower() in _UNSAFE_FOR_MERGE:
                return True
            # console commands can manipulate counters/world state; merging changes
            # cross-monitor ordering, so require no braced blocks/console commands? Keep
            # console commands allowed (they are ordered commands) but no control flow.
        else:
            if node.kind == "monitor":
                return True  # nested monitors are not part of this merge pass
            if _contains_unsafe_for_merge(node):
                return True
    return False


def merge_duplicate_monitors(block: Block, stats: dict) -> None:
    """Merge monitors in the same parent with identical event + conditions.

    Their bodies are concatenated in original order; this preserves both bodies' side effects
    but changes ordering relative to other monitors, so it is only done at the aggressive
    level and only when no terminating/control-flow commands (or nested monitors) are present.
    """
    groups: dict[tuple, list[Block]] = {}
    order: list[tuple] = []
    for node in block.commands:
        if isinstance(node, Block):
            merge_duplicate_monitors(node, stats)
        if isinstance(node, Block) and node.kind == "monitor":
            key = (node.header, tuple(c.text.strip() for c in node.conditions))
            if key not in groups:
                groups[key] = []
                order.append(key)
            groups[key].append(node)
    remove_ids = set()
    for key in order:
        group = groups[key]
        if len(group) < 2:
            continue
        if any(_contains_unsafe_for_merge(m) for m in group):
            continue
        target = group[0]
        for extra in group[1:]:
            target.commands.extend(extra.commands)
            remove_ids.add(id(extra))
            stats["merged_monitors"] += 1
    if remove_ids:
        block.commands = [n for n in block.commands if id(n) not in remove_ids]


def drop_unused_counters(block: Block, stats: dict) -> None:
    """Remove declare_counter declarations for counters never referenced elsewhere."""
    declarations: list[Command] = []
    texts: list[str] = []

    def walk(blk: Block) -> None:
        for node in blk.commands:
            if isinstance(node, Command):
                if node.name.lower() == "declare_counter":
                    declarations.append(node)
                else:
                    texts.append(node.name)
                    texts.append(node.args)
                    texts.extend(l.text for l in node.block)
            else:
                texts.append(node.header)
                texts.extend(c.text for c in node.conditions)
                walk(node)

    walk(block)
    unused: set[int] = set()
    for decl in declarations:
        words = decl.args.split()
        if not words:
            continue
        name = words[0]
        pattern = re.compile(r"(?<![A-Za-z0-9_])" + re.escape(name) + r"(?![A-Za-z0-9_])", re.I)
        if not any(pattern.search(t) for t in texts):
            unused.add(id(decl))
            stats["unused_counters"] += 1
    if unused:
        def prune(blk: Block) -> None:
            kept = []
            for node in blk.commands:
                if isinstance(node, Command) and id(node) in unused:
                    continue
                if isinstance(node, Block):
                    prune(node)
                kept.append(node)
            blk.commands = kept
        prune(block)


def apply_optimizations(root: Block, stats: dict, level: int) -> None:
    if level <= 0:
        return
    optimize_block(root, stats)
    if level >= 2:
        merge_duplicate_monitors(root, stats)
        drop_unused_counters(root, stats)


# ---------------------------------------------------------------------------
# Monitor-template/factoring analysis (report only; does not modify output)
# ---------------------------------------------------------------------------

_ATOM_RE = re.compile(r"[A-Za-z0-9_]+")


def _component_shape(text: str, keep_first_atom: bool):
    """Split a text into literal separators and atom placeholders.

    Returns (shape_string, slots) where each slot is (start, end, value) in `text`.
    With keep_first_atom the first atom stays literal (condition head / command name).
    """
    atoms = list(_ATOM_RE.finditer(text))
    shape = []
    slots = []
    pos = 0
    for idx, atom in enumerate(atoms):
        shape.append(text[pos:atom.start()])
        if keep_first_atom and idx == 0:
            shape.append(atom.group(0))
        else:
            shape.append("#")
            slots.append((atom.start(), atom.end(), atom.group(0)))
        pos = atom.end()
    shape.append(text[pos:])
    return "".join(shape), slots


def _monitor_lines(mon: "Block"):
    """Return (kind, lines) for a monitor with only plain commands, or None."""
    if not mon.header and mon.line.text.lower().startswith("monitor_conditions"):
        first = "monitor_conditions"
    elif mon.header:
        first = "monitor_event " + mon.header
    else:
        return None
    condition_lines = [c.text for c in mon.conditions]
    command_lines = []
    for node in mon.commands:
        if not isinstance(node, Command) or node.block:
            return None
        command_lines.append(node.line.text)
    return first, condition_lines, command_lines


def suggest_factoring(root: "Block") -> list[dict]:
    groups: list[dict] = []

    def walk(block: "Block"):
        monitors = []
        for node in block.commands:
            if isinstance(node, Block):
                walk(node)
                if node.kind == "monitor":
                    info = _monitor_lines(node)
                    if info is not None:
                        monitors.append((node, info))
        shapes: dict[tuple, list] = {}
        order = []
        for mon, (first, cond_lines, command_lines) in monitors:
            lines = [first] + cond_lines + command_lines
            shape = []
            slots = []  # (line_index, start, end) parallel to values
            values = []
            # Line 0: fixed event/monitor_conditions token.
            shape.append("E:" + first)
            for i in range(1, len(lines)):
                text = lines[i]
                is_condition = i <= len(cond_lines)
                keep_first = True  # condition head / command name
                sshape, found = _component_shape(text, keep_first_atom=keep_first)
                # Command lines: the first atom is the command name (fixed), rest vary.
                # Condition lines: the first atom is the condition head (fixed), rest vary.
                shape.append("C:" + sshape if is_condition else "M:" + sshape)
                for start, end, value in found:
                    slots.append((i, start, end))
                    values.append(value)
            key = tuple(shape)
            if key not in shapes:
                shapes[key] = []
                order.append(key)
            shapes[key].append({"mon": mon, "lines": lines, "slots": slots, "values": values,
                                "cond_count": len(cond_lines)})
        for key in order:
            entries = shapes[key]
            if len(entries) < 2:
                continue
            slot_count = len(entries[0]["values"])
            if slot_count == 0:
                continue
            varying = [i for i in range(slot_count) if any(e["values"][i] != entries[0]["values"][i] for e in entries)]
            if not varying or len(varying) > 8:
                continue
            params = []
            param_names = {}
            seen_vectors = {}
            for slot_index in varying:
                vector = tuple(e["values"][slot_index] for e in entries)
                if vector not in seen_vectors:
                    name = f"p{len(params)}"
                    seen_vectors[vector] = name
                    params.append({"name": name, "values": list(vector)})
                param_names[slot_index] = seen_vectors[vector]
            first_entry = entries[0]
            template_lines = list(first_entry["lines"])
            # Replace varying spans with {pN}, from the end so offsets stay valid.
            for line_index, start, end in sorted(first_entry["slots"], key=lambda x: (x[0], -x[1])):
                global_slot = first_entry["slots"].index((line_index, start, end))
                if global_slot in param_names:
                    line = template_lines[line_index]
                    template_lines[line_index] = line[:start] + "{" + param_names[global_slot] + "}" + line[end:]
            groups.append({
                "event": entries[0]["mon"].header or "monitor_conditions",
                "monitor_lines": [e["mon"].line.number for e in entries],
                "monitor_count": len(entries),
                "parameters": params,
                "template": template_lines,
            })

    walk(root)
    return groups


def format_factoring(groups: list[dict]) -> str:
    if not groups:
        return "factoring: no parameterizable monitor groups found"
    out = [f"factoring: {len(groups)} candidate group(s); {sum(g['monitor_count'] for g in groups)} monitors"]
    for i, group in enumerate(groups, 1):
        out.append(f"  group {i}: {group['event']}, {group['monitor_count']} monitors "
                   f"(lines {', '.join(str(n) for n in group['monitor_lines'])}), "
                   f"{len(group['parameters'])} parameter(s)")
        for param in group["parameters"]:
            out.append(f"    {param['name']} = {', '.join(param['values'])}")
        out.append("    template:")
        for line in group["template"]:
            out.append("      " + line)
    return "\n".join(out)


# ---------------------------------------------------------------------------
# Emission
# ---------------------------------------------------------------------------

def sq_string(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def _sq_tokens_for_factor(line: str):
    """Tokenize generated Squirrel: (kind, raw); comments are skipped."""
    tokens = []
    i = 0
    n = len(line)
    while i < n:
        c = line[i]
        if c in " \t":
            b = i
            while i < n and line[i] in " \t":
                i += 1
            tokens.append(("ws", line[b:i]))
            continue
        if line.startswith("//", i):
            break
        if c == '"':
            b = i
            i += 1
            while i < n:
                if line[i] == "\\" and i + 1 < n:
                    i += 2
                    continue
                if line[i] == '"':
                    i += 1
                    break
                i += 1
            tokens.append(("str", line[b:i]))
            continue
        if c.isdigit() or (c == "-" and i + 1 < n and line[i + 1].isdigit()):
            b = i
            i += 1
            while i < n and (line[i].isdigit() or line[i] == "."):
                i += 1
            tokens.append(("num", line[b:i]))
            continue
        if c.isalpha() or c == "_":
            b = i
            i += 1
            while i < n and (line[i].isalnum() or line[i] == "_"):
                i += 1
            tokens.append(("ident", line[b:i]))
            continue
        tokens.append(("punct", c))
        i += 1
    return tokens


def _parse_generated_monitor(text: str):
    lines = text.split("\n") if text else []
    literals = []
    skeleton = []
    for line_idx, line in enumerate(lines):
        pos = 0
        for kind, raw in _sq_tokens_for_factor(line):
            if kind in ("str", "num"):
                start = line.find(raw, pos)
                if start < 0:
                    return None
                literals.append((line_idx, start, start + len(raw), raw, kind))
                pos = start + len(raw)
                skeleton.append(("L", kind))
            else:
                skeleton.append((kind, raw))
    return {"lines": lines, "literals": literals, "skeleton": tuple(skeleton)}


class Emitter:
    def __init__(self, source_name: str, source_lines: bool = False, factor_monitors: bool = False):
        self.source_name = source_name
        self.source_lines = source_lines
        self.out: list[str] = []
        self.report: list[dict] = []
        self.indent = 0
        self.condition_count = 0
        self.command_count = 0
        self.monitor_count = 0
        self.factor_monitors = factor_monitors
        self.factor_plan: dict[int, tuple[str, str]] = {}
        self.factor_helpers: list[str] = []
        self.factor_stats = {"helpers": 0, "monitors": 0}

    def emit(self, text: str = "") -> None:
        self.out.append("    " * self.indent + text)

    def note(self, line: Line, reason: str, text: str) -> None:
        self.report.append({"line": line.number, "reason": reason, "text": text})

    # -- conditions ------------------------------------------------------
    def condition_expr(self, cond: Condition, ctx: str = "ctx") -> str:
        self.condition_count += 1
        text = cond.text.strip()
        neg = False
        while text.lower().startswith("not "):
            neg = not neg
            text = text[4:].strip()
        m = re.match(r"factiontype\s+(\w+)", text, re.I)
        if m:
            expr = f"(CS.factionType({ctx}) == {sq_string(m.group(1))})"
        else:
            m = re.match(r"i_comparecounter\s+(\w+)\s*(<=|>=|==|!=|<|>|=)\s*(\S+)", text, re.I)
            if m:
                op = "==" if m.group(2) == "=" else m.group(2)
                expr = f"CS.compareCounter({sq_string(m.group(1))}, {sq_string(op)}, {m.group(3)})"
            else:
                m = re.match(r"trait\s+(\w+)\s*(<=|>=|==|!=|<|>|=)\s*(\S+)", text, re.I)
                if m:
                    op = "==" if m.group(2) == "=" else m.group(2)
                    expr = f"CS.trait({ctx}, {sq_string(m.group(1))}, {sq_string(op)}, {m.group(3)})"
                else:
                    m = re.match(r"i_turnnumber\s*(<=|>=|==|!=|<|>|=)\s*(\S+)", text, re.I)
                    if m:
                        op = "==" if m.group(1) == "=" else m.group(1)
                        expr = f"CS.compareTurn({ctx}, {sq_string(op)}, {m.group(2)})"
                    else:
                        m = re.match(r"i_year\s*(<=|>=|==|!=|<|>|=)\s*(\S+)", text, re.I)
                        if m:
                            op = "==" if m.group(1) == "=" else m.group(1)
                            expr = f"CS.compareYear({ctx}, {sq_string(op)}, {m.group(2)})"
                        else:
                            m = re.match(r"(?:i_)?eventcounter\s+(\w+)\s*(<=|>=|==|!=|<|>|=)\s*(\S+)", text, re.I)
                            if m:
                                op = "==" if m.group(2) == "=" else m.group(2)
                                expr = f"CS.compareEventCounter({ctx}, {sq_string(m.group(1))}, {sq_string(op)}, {m.group(3)})"
                            else:
                                m = re.match(r"settlementname\s+(.+)", text, re.I)
                                if m:
                                    expr = f"CS.settlementIs({ctx}, {sq_string(m.group(1).strip())})"
                                else:
                                    m = re.match(r"buildingname\s+(.+)", text, re.I)
                                    if m:
                                        expr = f"CS.buildingIs({ctx}, {sq_string(m.group(1).strip())})"
                                    else:
                                        m = re.match(r"factionisalive\s+(\w+)", text, re.I)
                                        if m:
                                            expr = f"CS.factionIsAlive({ctx}, {sq_string(m.group(1))})"
                                        else:
                                            m = re.match(r"i_isplayerTurn", text, re.I)
                                            if m:
                                                expr = f"CS.isPlayerTurn({ctx})"
                                            else:
                                                m = re.match(r"i_treasury\s*(<=|>=|==|!=|<|>|=)\s*(\S+)", text, re.I)
                                                if m:
                                                    op = "==" if m.group(1) == "=" else m.group(1)
                                                    expr = f"CS.compareTreasury({ctx}, {sq_string(op)}, {m.group(2)})"
                                                else:
                                                    m = re.match(r"i_settlementowner\s+(\S+)\s+(\S+)", text, re.I)
                                                    if m:
                                                        expr = f"CS.settlementOwner({ctx}, {sq_string(m.group(1))}, {sq_string(m.group(2))})"
                                                    else:
                                                        m = re.match(r"settlementbuildingexists\s*(<=|>=|==|!=|<|>|=)?\s*(\S+)", text, re.I)
                                                        if m:
                                                            op = m.group(1) or ">="
                                                            op = "==" if op == "=" else op
                                                            expr = f"CS.settlementBuildingExists({ctx}, {sq_string(m.group(2))}, {sq_string(op)})"
                                                        else:
                                                            expr = f"CS.condition({ctx}, {sq_string(text)})"
                                                            self.note(cond.line, "unmapped-condition", text)
        return f"!({expr})" if neg else expr

    def combine_conditions(self, conditions: list[Condition]) -> str:
        parts: list[tuple[str, str]] = []  # (joiner, expr)
        for cond in conditions:
            text = cond.text.strip()
            joiner = ""
            low = text.lower()
            if low.startswith("and "):
                joiner = "and"; text = text[4:].strip()
            elif low.startswith("or "):
                joiner = "or"; text = text[3:].strip()
            parts.append((joiner, self.condition_expr(Condition(cond.line, text))))
        if not parts:
            return "true"
        expr = parts[0][1]
        for joiner, part in parts[1:]:
            expr = f"{expr} {joiner or 'and'} {part}"
        return expr

    # -- commands --------------------------------------------------------
    def command_statement(self, cmd: Command) -> Optional[str]:
        self.command_count += 1
        name = cmd.name.lower()
        args = cmd.args
        if name in ("terminate_monitor",):
            return "return;"
        if name in ("break",):
            return "break;"
        if name in ("return",):
            return "return;"
        if name in ("set_label",):
            label = args.split()[0] if args.split() else ""
            return f"CS.setLabel({sq_string(label)});"
        if name in ("goto",):
            label = args.split()[0] if args.split() else ""
            self.note(cmd.line, "control-flow-goto", cmd.line.text)
            return f"CS.goto({sq_string(label)});"
        if name in ("terminate_script",):
            return "CS.terminate(); return;"
        if name in ("wait_monitors",):
            return "CS.waitMonitors();"
        if name in ("declare_counter",):
            return f"CS.declareCounter({sq_string(args.split()[0])});" if args.split() else "CS.unsupportedCommand(" + sq_string(cmd.line.text) + ");"
        if name in ("inc_counter", "set_counter"):
            words = args.split()
            fn = "incCounter" if name == "inc_counter" else "setCounter"
            if len(words) >= 2:
                return f"CS.{fn}({sq_string(words[0])}, {words[1]});"
            return f"CS.unsupportedCommand({sq_string(cmd.line.text)});"
        if name in ("console_command",):
            return f"CS.consoleCommand({sq_string(args)});"
        if name in ("historic_event",):
            return f"CS.historicEvent({sq_string(args)});"
        if name in ("set_faction_standing",):
            w = args.split()
            if len(w) >= 3:
                return f"CS.setFactionStanding({sq_string(w[0])}, {sq_string(w[1])}, {w[2]});"
        if name in ("kill_character",):
            w = args.split()
            if w:
                return f"CS.killCharacter({sq_string(w[0])});"
        if name in ("set_event_counter",):
            w = args.split()
            if len(w) >= 2:
                return f"CS.setEventCounter({sq_string(w[0])}, {w[1]});"
        if name in ("give_trait",):
            w = args.split()
            if len(w) >= 3:
                return f"CS.giveTrait({sq_string(w[0])}, {sq_string(w[1])}, {w[2]});"
        if name in BLOCK_COMMANDS and cmd.block:
            fields = ", ".join(sq_string(l.text) for l in cmd.block)
            return f"CS.commandBlock({sq_string(name)}, {{ {fields} }});"
        if cmd.block:
            fields = ", ".join(sq_string(l.text) for l in cmd.block)
            self.note(cmd.line, "unsupported-command-block", cmd.line.text)
            return f"CS.commandBlock({sq_string(name)}, {{ {fields} }});"
        self.note(cmd.line, "unsupported-command", cmd.line.text)
        return f"CS.command({sq_string(cmd.line.text)});"

    # -- blocks ----------------------------------------------------------
    def emit_block(self, block: Block) -> None:
        for node in block.commands:
            if self.source_lines:
                src = os.path.basename(node.line.file) if node.line.file else self.source_name
                self.emit(f"// {src}:{node.line.number}")
            if isinstance(node, Command):
                stmt = self.command_statement(node)
                if stmt:
                    self.emit(stmt)
                continue
            assert isinstance(node, Block)
            if node.kind == "monitor":
                if id(node) in self.factor_plan:
                    name, args, cond_count, cmd_count = self.factor_plan[id(node)]
                    self.monitor_count += 1
                    self.condition_count += cond_count
                    self.command_count += cmd_count
                    self.emit(f"{name}({args});")
                else:
                    self._emit_monitor_node(node)
            elif node.kind == "while":
                cond = self.combine_conditions(node.conditions)
                if node.negated:
                    cond = f"!({cond})"
                if node.holding:
                    self.emit(f"CS.holdingWhile(function() {{ return {cond}; }}, function() {{")
                    self.indent += 1
                    self.emit_block(node)
                    self.indent -= 1
                    self.emit("});")
                else:
                    self.emit(f"while ({cond}) {{")
                    self.indent += 1
                    self.emit_block(node)
                    self.indent -= 1
                    self.emit("}")
            elif node.kind == "for":
                self.emit_for_each(node)
            elif node.kind == "if":
                cond = self.combine_conditions(node.conditions)
                if node.negated:
                    cond = f"!({cond})"
                self.emit(f"if ({cond}) {{")
                self.indent += 1
                self.emit_block(node)
                self.indent -= 1
                if node.else_block is not None:
                    self.emit("} else {")
                    self.indent += 1
                    self.emit_block(node.else_block)
                    self.indent -= 1
                self.emit("}")
            else:
                # nested plain script block
                self.emit_block(node)

    def _emit_monitor_node(self, node: Block) -> None:
        self.monitor_count += 1
        if node.header and node.line.text.lower().startswith("monitor_event"):
            cond = self.combine_conditions(node.conditions)
            self.emit(f"CS.onEvent({sq_string(node.header)}, function({ 'ctx' }) {{")
        else:
            cond = self.combine_conditions(node.conditions)
            self.emit(f"CS.onConditions(function(ctx) {{")
        self.indent += 1
        if node.conditions:
            self.emit(f"if (!({cond})) {{ return; }}")
        self.emit_block(node)
        self.indent -= 1
        self.emit("});")

    def _render_monitor(self, node: Block) -> str:
        sub = Emitter(self.source_name, source_lines=False, factor_monitors=False)
        sub.indent = 0
        sub._emit_monitor_node(node)
        return "\n".join(sub.out)

    def _build_factor_plan(self, root: Block) -> None:
        candidates: list[Block] = []

        def walk(block: Block, inside_monitor: bool) -> None:
            for node in block.commands:
                if not isinstance(node, Block):
                    continue
                if node.kind == "monitor":
                    if not inside_monitor:
                        candidates.append(node)
                    walk(node, True)
                else:
                    walk(node, inside_monitor)

        walk(root, False)

        def count_commands(blk: Block) -> int:
            total = 0
            for node in blk.commands:
                if isinstance(node, Command):
                    total += 1
                else:
                    total += count_commands(node)
            return total

        entries = []
        for mon in candidates:
            parsed = _parse_generated_monitor(self._render_monitor(mon))
            if parsed is not None:
                entries.append({"mon": mon, **parsed,
                                "event": mon.header or "monitor_conditions",
                                "condition_count": len(mon.conditions),
                                "command_count": count_commands(mon)})
        groups: dict[tuple, list[dict]] = {}
        order = []
        for entry in entries:
            key = (entry["event"], entry["skeleton"])
            if key not in groups:
                groups[key] = []
                order.append(key)
            groups[key].append(entry)
        helper_index = 0
        for key in order:
            group = groups[key]
            if len(group) < 2:
                continue
            literal_count = len(group[0]["literals"])
            if literal_count == 0:
                continue
            varying = [li for li in range(literal_count)
                       if any(e["literals"][li][3] != group[0]["literals"][li][3] for e in group)]
            if not varying or len(varying) > 8:
                continue
            name = f"__s2s_monitor_factory_{helper_index}"
            helper_index += 1
            params = [f"p{i}" for i in range(len(varying))]
            body_lines = list(group[0]["lines"])
            by_line: dict[int, list[tuple[int, int, str]]] = {}
            for param_idx, li in enumerate(varying):
                line_idx, start, end, _raw, _kind = group[0]["literals"][li]
                by_line.setdefault(line_idx, []).append((start, end, params[param_idx]))
            for line_idx, repls in by_line.items():
                line = body_lines[line_idx]
                for start, end, pname in sorted(repls, reverse=True):
                    line = line[:start] + pname + line[end:]
                body_lines[line_idx] = line
            self.factor_helpers.append(f"function {name}({', '.join(params)}) {{")
            for line in body_lines:
                self.factor_helpers.append("    " + line)
            self.factor_helpers.append("}")
            self.factor_helpers.append("")
            for entry in group:
                args = ", ".join(entry["literals"][li][3] for li in varying)
                self.factor_plan[id(entry["mon"])] = (name, args, entry["condition_count"],
                                                     entry["command_count"])
                self.factor_stats["monitors"] += 1
        self.factor_stats["helpers"] = helper_index

    def emit_for_each(self, node: Block) -> None:
        words = tokenize(node.for_header)
        if not words:
            self.note(node.line, "unsupported-for-each", node.line.text)
            self.emit(f"CS.command({sq_string(node.line.text)});")
            return
        iterator = words[0]
        scope = ""
        ident = ""
        if len(words) > 1:
            try:
                in_idx = [w.lower() for w in words].index("in")
                scope = words[in_idx + 1] if len(words) > in_idx + 1 else ""
                ident = words[in_idx + 2] if len(words) > in_idx + 2 else ""
            except ValueError:
                self.note(node.line, "unsupported-for-each", node.line.text)
                self.emit(f"CS.command({sq_string(node.line.text)});")
                return
        scope = scope.strip('"')
        ident = ident.strip('"')
        self.emit(f"CS.forEach({sq_string(iterator)}, {sq_string(scope)}, {sq_string(ident)}, function(item, ctx) {{")
        self.indent += 1
        self.emit_block(node)
        self.indent -= 1
        self.emit("});")

    def emit_file(self, root: Block) -> str:
        self.out = []
        self.emit("// Generated by totalwar-script-converter from " + os.path.basename(self.source_name))
        self.emit("// Structure is preserved; unmapped conditions/commands go through")
        self.emit("// campaign_script_compat.nut and are listed in the conversion report.")
        self.emit("// for_each/while_not/holding_while/include_script are lowered; goto/set_label")
        self.emit("// go through control-flow shims and are reported.")
        self.emit('local CS = import("campaign_script_compat.nut");')
        self.emit()
        for node in root.commands:
            if isinstance(node, Command) and node.name.lower() == "declare_counter" and node.args.split():
                self.emit(f"CS.declareCounterPersistent({sq_string(node.args.split()[0])});")
        if any(isinstance(n, Command) and n.name.lower() == "declare_counter" for n in root.commands):
            self.emit()
        if self.factor_monitors:
            self._build_factor_plan(root)
            while self.factor_helpers and self.factor_helpers[-1] == "":
                self.factor_helpers.pop()
            for helper_line in self.factor_helpers:
                self.emit(helper_line)
            if self.factor_helpers:
                self.emit()
        self.emit_block(root)
        self.emit()
        self.emit("return {};")
        return "\n".join(self.out) + "\n"


def convert(src: str, dst: str, report_json: Optional[str] = None, source_lines: bool = False,
            optimize: bool = False, aggressive: bool = False, factor_helpers: bool = False) -> dict:
    root, lines, included = parse_file(src)
    stats = new_optimization_stats()
    apply_optimizations(root, stats, 2 if aggressive else (1 if optimize else 0))
    emitter = Emitter(src, source_lines=source_lines, factor_monitors=factor_helpers)
    text = emitter.emit_file(root)
    with open(dst, "w", encoding="utf-8") as fh:
        fh.write(text)
    report = {
        "source": os.path.basename(src),
        "output": os.path.basename(dst),
        "source_lines": len(lines),
        "output_lines": text.count("\n"),
        "monitors": emitter.monitor_count,
        "conditions": emitter.condition_count,
        "commands": emitter.command_count,
        "optimizations": stats,
        "included": included,
        "unsupported": emitter.report,
        "unmapped_count": len(emitter.report),
    }
    if factor_helpers:
        report["factored"] = dict(emitter.factor_stats)
    if report_json:
        with open(report_json, "w", encoding="utf-8") as fh:
            json.dump(report, fh, indent=1)
    return report


def analyze(src: str, optimize: bool = False, aggressive: bool = False) -> dict:
    root, lines, included = parse_file(src)
    stats = new_optimization_stats()
    apply_optimizations(root, stats, 2 if aggressive else (1 if optimize else 0))
    emitter = Emitter(src)
    text = emitter.emit_file(root)
    return {
        "source": os.path.basename(src),
        "source_lines": len(lines),
        "output_lines": text.count("\n"),
        "monitors": emitter.monitor_count,
        "conditions": emitter.condition_count,
        "commands": emitter.command_count,
        "optimizations": stats,
        "included": included,
        "unsupported": emitter.report,
        "unmapped_count": len(emitter.report),
    }


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="Convert a Total War campaign text script to a Squirrel module.")
    ap.add_argument("input", nargs="?", help="campaign_script.txt")
    ap.add_argument("output", nargs="?", help="output .nut file (optional with --check)")
    ap.add_argument("--report", help="write a JSON conversion report here")
    ap.add_argument("--from", dest="source_profile", help="source format profile id (default: rtw-text)")
    ap.add_argument("--to", dest="target_profile", help="target format profile id (default: rex-squirrel)")
    ap.add_argument("--list-profiles", action="store_true", help="list format profiles and exit")
    ap.add_argument("--data-dir", help="data directory containing EDB/resource files for data-aware conversions")
    ap.add_argument("--edb", help="export_descr_buildings.txt for hidden-resource mapping")
    ap.add_argument("--resources", help="descr_sm_resources.txt for RR hidden-resource mapping")
    ap.add_argument("--strict", action="store_true", help="exit non-zero if anything is unmapped")
    ap.add_argument("--check", action="store_true", help="parse and report only; do not write output")
    ap.add_argument("--source-lines", action="store_true", help="emit // file:line comments for each element")
    ap.add_argument("--optimize", action="store_true", help="run the optional output optimization pass")
    ap.add_argument("--factor-helpers", action="store_true",
                    help="emit helper functions for monitors that differ only in literals")
    ap.add_argument("--suggest-factoring", action="store_true",
                    help="analyze monitors that differ only in parameter-like tokens and print a helper template")
    ap.add_argument("--check-updates", action="store_true", help="check GitHub for a newer release")
    ap.add_argument("--version", action="store_true", help="print the converter version")
    ap.add_argument("--aggressive", action="store_true",
                    help="aggressive optimization (implies --optimize): drop unused counters and merge duplicate monitors")
    args = ap.parse_args(argv)
    if args.version:
        print(f"totalwar-script-converter {VERSION}")
        return 0
    if args.list_profiles:
        try:
            import twscript_convert
            print(twscript_convert.list_profiles_text(), end="")
            return 0
        except Exception as exc:
            print(f"totalwar-script-converter: {exc}", file=sys.stderr)
            return 1
    if args.source_profile or args.target_profile:
        source_profile = args.source_profile or "rtw-text"
        target_profile = args.target_profile or "rex-squirrel"
        if args.input is None:
            ap.print_usage()
            return 1
        if not args.check and not args.output:
            print("totalwar-script-converter: output path is required unless --check is used", file=sys.stderr)
            return 1
        try:
            import twscript_convert
            if args.check:
                # Parse-only profile check: emit to /dev/null but still report.
                report = twscript_convert.convert_between(
                    args.input, os.devnull, source_profile, target_profile,
                    report_json=args.report, edb=args.edb, resources=args.resources,
                    data_dir=args.data_dir, optimize=args.optimize, aggressive=args.aggressive,
                    factor_helpers=args.factor_helpers, source_lines=args.source_lines)
            else:
                report = twscript_convert.convert_between(
                    args.input, args.output, source_profile, target_profile,
                    report_json=args.report, edb=args.edb, resources=args.resources,
                    data_dir=args.data_dir, optimize=args.optimize, aggressive=args.aggressive,
                    factor_helpers=args.factor_helpers, source_lines=args.source_lines)
        except Exception as exc:
            print(f"totalwar-script-converter: {exc}", file=sys.stderr)
            return 1
        print(f"{'checked' if args.check else 'converted'} {report['source_lines']} source lines -> "
              f"{report['output_lines']} target lines ({report['source_profile']} -> {report['target_profile']})")
        print(f"monitors: {report['monitors']}, conditions: {report['conditions']}, commands: {report['commands']}, "
              f"unmapped: {report['unmapped_count']}, hidden mapped: {report['hidden_mapped']}")
        if report.get("data_sources"):
            print("data: " + ", ".join(report["data_sources"]))
        if report.get("hidden_reversed"):
            print(f"hidden conditions reversed: {report['hidden_reversed']}")
        for item in report.get("unsupported", []):
            if isinstance(item, dict):
                print(f"  line {item.get('line')}: {item.get('reason')}: {item.get('text')}")
            else:
                print(f"  {item}")
        if args.check_updates:
            print(check_updates())
        if args.strict and report["unmapped_count"]:
            print(f"strict: failing because {report['unmapped_count']} item(s) are unmapped", file=sys.stderr)
            return 2
        return 0
    if args.input is None:
        if args.check_updates:
            print(check_updates())
            return 0
        ap.print_usage()
        return 1
    if not args.check and not args.output:
        print("totalwar-script-converter: output path is required unless --check is used", file=sys.stderr)
        return 1
    try:
        if args.check:
            report = analyze(args.input, optimize=args.optimize, aggressive=args.aggressive)
        else:
            report = convert(args.input, args.output, args.report, source_lines=args.source_lines,
                             optimize=args.optimize, aggressive=args.aggressive,
                             factor_helpers=args.factor_helpers)
    except (ParseError, OSError) as exc:
        print(f"totalwar-script-converter: {exc}", file=sys.stderr)
        return 1
    print(f"{'checked' if args.check else 'converted'} {report['source_lines']} source lines -> "
          f"{report['output_lines']} Squirrel lines")
    print(f"monitors: {report['monitors']}, conditions: {report['conditions']}, commands: {report['commands']}, "
          f"unmapped: {report['unmapped_count']}")
    if args.optimize or args.aggressive:
        opt = report["optimizations"]
        print(f"optimized: dead statements {opt['dead_statements']}, empty monitors {opt['empty_monitors']}, "
              f"constant ifs {opt['constant_ifs']}, trailing returns {opt['trailing_returns']}")
        if args.aggressive:
            print(f"aggressive: unused counters {opt['unused_counters']}, merged monitors {opt['merged_monitors']}")
    if args.factor_helpers:
        factored = report.get("factored", {})
        print(f"factored: {factored.get('helpers', 0)} helper(s), {factored.get('monitors', 0)} monitor(s) replaced")
    if report["included"]:
        print("included: " + ", ".join(report["included"]))
    if args.suggest_factoring:
        try:
            root, _lines, _included = parse_file(args.input)
            print(format_factoring(suggest_factoring(root)))
        except (ParseError, OSError) as exc:
            print(f"totalwar-script-converter: factoring analysis failed: {exc}", file=sys.stderr)
            return 1
    for item in report["unsupported"]:
        print(f"  line {item['line']}: {item['reason']}: {item['text']}")
    if args.check_updates:
        print(check_updates())
    if args.strict and report["unmapped_count"]:
        print(f"strict: failing because {report['unmapped_count']} item(s) are unmapped", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
