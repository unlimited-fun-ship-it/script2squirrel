#!/usr/bin/env python3
"""Lua emitter for the shared IR.

This emits a generic Lua module through campaign_script_compat.lua. It is the
Lua counterpart of the Squirrel emitter, not a complete M2TWEOP API binding.
"""
from __future__ import annotations

from twscript_ir import Block, Command, Condition


def lua_string(value: str) -> str:
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'


class LuaEmitter:
    def __init__(self, source_name: str):
        self.source_name = source_name
        self.out: list[str] = []
        self.report: list[dict] = []
        self.monitor_count = 0
        self.condition_count = 0
        self.command_count = 0

    def emit(self, line: str = "") -> None:
        self.out.append(line)

    def note(self, line, reason: str, text: str) -> None:
        self.report.append({"line": getattr(line, "number", 0), "reason": reason, "text": text})

    def condition_parts(self, conditions: list[Condition]) -> tuple[list[str], list[int]]:
        parts: list[tuple[str, int]] = []
        for cond in conditions:
            text = cond.text.strip()
            joiner = ""
            low = text.lower()
            if low.startswith("and "):
                joiner, text = "and", text[4:].strip()
            elif low.startswith("or "):
                joiner, text = "or", text[3:].strip()
            neg = False
            while text.lower().startswith("not "):
                neg = not neg
                text = text[4:].strip()
            expr = f"CS.condition(ctx, {lua_string(text)})"
            if neg:
                expr = f"not ({expr})"
            parts.append((joiner, expr))
            self.condition_count += 1
        return [p[1] for p in parts], [p[0] == "or" for p in parts]

    def combined_conditions(self, conditions: list[Condition]) -> str:
        if not conditions:
            return "true"
        exprs, ors = self.condition_parts(conditions)
        result = exprs[0]
        for index, expr in enumerate(exprs[1:], start=1):
            result = f"{result} {'or' if ors[index] else 'and'} {expr}"
        return result

    def command_statement(self, cmd: Command) -> str:
        self.command_count += 1
        name = cmd.name.lower()
        if name == "terminate_monitor":
            return "return"
        if name == "break":
            return "break"
        if name == "return":
            return "return"
        if name == "declare_counter":
            words = cmd.args.split()
            if words:
                return f"CS.declareCounterPersistent({lua_string(words[0])})"
        if cmd.block:
            self.note(cmd.line, "lua-block-command", cmd.line.text)
            return f"CS.command({lua_string(cmd.line.text)})"
        return f"CS.command({lua_string(cmd.line.text)})"

    def emit_block(self, block: Block, indent: int) -> None:
        pad = "    " * indent
        if block.kind == "script":
            for child in block.commands:
                self.emit_node(child, indent)
            return
        if block.kind == "monitor":
            self.monitor_count += 1
            if block.header:
                self.emit(pad + f"CS.onEvent({lua_string(block.header)}, function(ctx)")
            else:
                self.emit(pad + "CS.onConditions(function(ctx)")
            cond = self.combined_conditions(block.conditions)
            if cond != "true":
                self.emit(pad + f"    if not ({cond}) then return end")
            for child in block.commands:
                self.emit_node(child, indent + 1)
            self.emit(pad + "end);")
            return
        if block.kind == "if":
            cond = self.combined_conditions(block.conditions or ([Condition(block.line, block.header)] if block.header else []))
            if block.negated:
                cond = f"not ({cond})"
            self.emit(pad + f"if {cond} then")
            for child in block.commands:
                self.emit_node(child, indent + 1)
            if block.else_block is not None:
                self.emit(pad + "else")
                for child in block.else_block.commands:
                    self.emit_node(child, indent + 1)
            self.emit(pad + "end")
            return
        if block.kind == "while":
            cond = self.combined_conditions(block.conditions or ([Condition(block.line, block.header)] if block.header else []))
            if block.negated:
                cond = f"not ({cond})"
            if block.holding:
                self.note(block.line, "lua-holding-while", block.header)
            self.emit(pad + f"while {cond} do")
            for child in block.commands:
                self.emit_node(child, indent + 1)
            self.emit(pad + "end")
            return
        if block.kind == "for":
            self.note(block.line, "lua-for-each", block.for_header)
            self.emit(pad + f"CS.forEach({lua_string(block.for_header)}, function(item, ctx)")
            for child in block.commands:
                self.emit_node(child, indent + 1)
            self.emit(pad + "end);")
            return
        raise ValueError(f"cannot emit block kind {block.kind!r}")

    def emit_node(self, node, indent: int) -> None:
        if isinstance(node, Command):
            statement = self.command_statement(node)
            self.emit("    " * indent + statement + ";")
            return
        self.emit_block(node, indent)

    def emit_file(self, root: Block) -> str:
        self.emit("-- Generated by totalwar-script-converter from " + self.source_name)
        self.emit("-- Generic Lua target; host API is provided by campaign_script_compat.lua.")
        self.emit('local CS = require("campaign_script_compat")')
        self.emit()
        for child in root.commands:
            self.emit_node(child, 0)
        self.emit()
        self.emit("return {}")
        return "\n".join(self.out) + "\n"
