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
from dataclasses import dataclass, field
from typing import Optional

# ---------------------------------------------------------------------------
# Parsing
# ---------------------------------------------------------------------------

BLOCK_ENDS = {
    "end_script": "script",
    "end_monitor": "monitor",
    "end_while": "while",
    "end_if": "if",
}

OPENERS = {
    "script": "script",
    "monitor_event": "monitor",
    "monitor_conditions": "monitor",
    "while": "while",
    "if": "if",
    "if_not": "if",
}

# commands that take a { ... } block on the following lines
BLOCK_COMMANDS = {
    "spawn_army", "spawn_character", "spawn_character_child", "historic_event",
    "create_unit", "move", "reposition_character", "set_event_counter",
    "spawn_battle", "capture_settlement", "create_mission",
}


@dataclass
class Line:
    number: int
    text: str          # code text with comments stripped
    comment: str = ""  # original ; comment (for output notes)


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


class ParseError(Exception):
    pass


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
                lines.append(Line(n, code, comment))
    return lines


def tokenize(line: str) -> list[str]:
    # approximate tokenizer: commands/conditions are whitespace separated except quoted strings
    return re.findall(r'"(?:\\.|[^"])*"|\S+', line)


class Parser:
    def __init__(self, lines: list[Line]):
        self.lines = lines
        self.pos = 0
        self.warnings: list[str] = []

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
                child = Block(OPENERS[head], line, negated=(head == "if_not"))
                if head in ("monitor_event", "monitor_conditions"):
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
        return first in ("and", "or", "not") or first in CONDITION_HEADS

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
CONDITION_HEADS = {
    "factiontype", "factionisalive", "i_comparecounter", "i_counter", "trait",
    "attribute", "isalive", "i_settlementowner", "settlementname", "i_buildingexists",
    "i_buildingqueued", "i_unitcount", "i_characterlocal", "i_inbattle", "i_wonbattle",
    "i_capture", "i_ismarried", "i_femalerecord", "i_agent", "i_network", "i_culture",
    "i_faction", "i_settlementlevel", "i_region", "i_leader", "i_senate", "i_loyalty",
    "i_turnnumber", "i_year", "i_season", "i_isfactionalive", "career", "militaryservice",
    "i_hasancillary", "i_hasoffice", "i_issettlementowner", "i_isally", "i_war",
    "diplomacy", "i_treasury", "i_numunits", "i_numbuildings", "i_army", "i_navy",
    "i_trait", "i_ancillary", "i_eventcounter", "test", "not", "and", "or",
}


def parse_file(path: str) -> tuple[Block, list[Line]]:
    lines = read_lines(path)
    if not lines:
        raise ParseError("empty script")
    parser = Parser(lines)
    return parser.parse(), lines


# ---------------------------------------------------------------------------
# Emission
# ---------------------------------------------------------------------------

def sq_string(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


class Emitter:
    def __init__(self, source_name: str):
        self.source_name = source_name
        self.out: list[str] = []
        self.report: list[dict] = []
        self.indent = 0

    def emit(self, text: str = "") -> None:
        self.out.append("    " * self.indent + text)

    def note(self, line: Line, reason: str, text: str) -> None:
        self.report.append({"line": line.number, "reason": reason, "text": text})

    # -- conditions ------------------------------------------------------
    def condition_expr(self, cond: Condition, ctx: str = "ctx") -> str:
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
        name = cmd.name.lower()
        args = cmd.args
        if name in ("terminate_monitor",):
            return "return;"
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
            if isinstance(node, Command):
                stmt = self.command_statement(node)
                if stmt:
                    self.emit(stmt)
                continue
            assert isinstance(node, Block)
            if node.kind == "monitor":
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
            elif node.kind == "while":
                cond = self.combine_conditions(node.conditions)
                self.emit(f"while ({cond}) {{")
                self.indent += 1
                self.emit_block(node)
                self.indent -= 1
                self.emit("}")
            elif node.kind == "if":
                cond = self.combine_conditions(node.conditions)
                if node.negated:
                    cond = f"!({cond})"
                self.emit(f"if ({cond}) {{")
                self.indent += 1
                self.emit_block(node)
                self.indent -= 1
                self.emit("}")
            else:
                # nested plain script block
                self.emit_block(node)

    def emit_file(self, root: Block) -> str:
        self.out = []
        self.emit("// Generated by script2squirrel from " + os.path.basename(self.source_name))
        self.emit("// Structure is preserved; unmapped conditions/commands go through")
        self.emit("// campaign_script_compat.nut and are listed in the conversion report.")
        self.emit('local CS = import("campaign_script_compat.nut");')
        self.emit()
        for node in root.commands:
            if isinstance(node, Command) and node.name.lower() == "declare_counter" and node.args.split():
                self.emit(f"CS.declareCounterPersistent({sq_string(node.args.split()[0])});")
        if any(isinstance(n, Command) and n.name.lower() == "declare_counter" for n in root.commands):
            self.emit()
        self.emit_block(root)
        self.emit()
        self.emit("return {};")
        return "\n".join(self.out) + "\n"


def convert(src: str, dst: str, report_json: Optional[str] = None) -> dict:
    root, lines = parse_file(src)
    emitter = Emitter(src)
    text = emitter.emit_file(root)
    with open(dst, "w", encoding="utf-8") as fh:
        fh.write(text)
    report = {
        "source": os.path.basename(src),
        "output": dst,
        "source_lines": len(lines),
        "output_lines": text.count("\n"),
        "monitors": text.count("CS.onEvent(") + text.count("CS.onConditions("),
        "unsupported": emitter.report,
        "unmapped_count": len(emitter.report),
    }
    if report_json:
        with open(report_json, "w", encoding="utf-8") as fh:
            json.dump(report, fh, indent=1)
    return report


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="Convert a Total War campaign text script to a Squirrel module.")
    ap.add_argument("input", help="campaign_script.txt")
    ap.add_argument("output", help="output .nut file")
    ap.add_argument("--report", help="write a JSON conversion report here")
    args = ap.parse_args(argv)
    try:
        report = convert(args.input, args.output, args.report)
    except (ParseError, OSError) as exc:
        print(f"script2squirrel: {exc}", file=sys.stderr)
        return 1
    print(f"converted {report['source_lines']} source lines -> {report['output_lines']} Squirrel lines")
    print(f"unsupported items: {len(report['unsupported'])}")
    for item in report["unsupported"]:
        print(f"  line {item['line']}: {item['reason']}: {item['text']}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
