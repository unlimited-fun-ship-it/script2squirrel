#!/usr/bin/env python3
"""Profile-driven conversion pipeline over the shared IR."""
from __future__ import annotations

import json
import os
from typing import Optional

from twscript_data import DataContext, load_data_context
from twscript_ir import Block
from twscript_profile import Profile, get_profile, load_profiles
from twscript_text import TransformResult, count_ir, emit_text, transform_conditions
from twscript_lua import LuaEmitter


class ConversionError(Exception):
    pass


def list_profiles_text() -> str:
    rows = ["id\tlabel\tparse\temit\tstatus"]
    for profile in sorted(load_profiles().values(), key=lambda p: p.id):
        rows.append(f"{profile.id}\t{profile.label}\t{profile.parse}\t{profile.emit}\t{profile.status}")
    return "\n".join(rows) + "\n"


def _load_core():
    # Lazy import avoids a module cycle: the core owns the parser/Emitter.
    import totalwar_script_converter as core
    return core


def convert_between(src: str, dst: str, source_id: str, target_id: str,
                    report_json: Optional[str] = None,
                    edb: Optional[str] = None, resources: Optional[str] = None,
                    data_dir: Optional[str] = None,
                    optimize: bool = False, aggressive: bool = False,
                    factor_helpers: bool = False, source_lines: bool = False) -> dict:
    core = _load_core()
    source = get_profile(source_id)
    target = get_profile(target_id)
    if not source.parse:
        raise ConversionError(f"profile {source.id!r} has no parser")
    if not target.emit:
        raise ConversionError(f"profile {target.id!r} has no emitter")
    if target.family not in ("squirrel", "lua", "text-script"):
        raise ConversionError(f"unsupported target family {target.family!r}")

    root, lines, included = core.parse_file(src, source.parser_condition_heads())
    if optimize or aggressive:
        stats = core.new_optimization_stats()
        core.apply_optimizations(root, stats, 2 if aggressive else 1)
    else:
        stats = core.new_optimization_stats()

    data: DataContext = load_data_context(edb=edb, resources=resources, data_dir=data_dir)
    transform = TransformResult()
    transform_conditions(root, source.id, target.id, data.hidden_resources, transform)
    if source.id == "rr-text" and target.id in ("rex-text", "rex-squirrel", "m2ex-squirrel", "lua"):
        if not data.hidden_resources:
            transform.lossy.append("no EDB/descr_sm_resources data; hidden-resource conditions were not remapped")

    if target.family == "squirrel":
        emitter = core.Emitter(src, source_lines=source_lines, factor_monitors=factor_helpers)
        text = emitter.emit_file(root)
        unsupported = list(emitter.report)
        counts = {
            "monitors": emitter.monitor_count,
            "conditions": emitter.condition_count,
            "commands": emitter.command_count,
        }
        factored = dict(emitter.factor_stats) if factor_helpers else {}
    elif target.family == "lua":
        emitter = LuaEmitter(os.path.basename(src))
        text = emitter.emit_file(root)
        unsupported = list(emitter.report)
        counts = {
            "monitors": emitter.monitor_count,
            "conditions": emitter.condition_count,
            "commands": emitter.command_count,
        }
        factored = {}
        if included:
            transform.lossy.append("include_script files were expanded; includes are not preserved in Lua output")
    else:
        text = emit_text(root, target.id)
        unsupported = []
        counts = count_ir(root)
        factored = {}
        if included:
            transform.lossy.append("include_script files were expanded; includes are not preserved in text output")

    with open(dst, "w", encoding="utf-8") as fh:
        fh.write(text)
    report = {
        "source": os.path.basename(src),
        "output": os.path.basename(dst),
        "source_profile": source.id,
        "target_profile": target.id,
        "source_lines": len(lines),
        "output_lines": text.count("\n"),
        "monitors": counts["monitors"],
        "conditions": counts["conditions"],
        "commands": counts["commands"],
        "optimizations": stats,
        "included": included,
        "data_sources": data.sources,
        "hidden_resources": len(data.hidden_resources),
        "hidden_mapped": transform.hidden_mapped,
        "hidden_reversed": transform.hidden_reversed,
        "unsupported": unsupported + transform.lossy,
        "unmapped_count": len(unsupported) + len(transform.lossy),
    }
    if factored:
        report["factored"] = factored
    if report_json:
        with open(report_json, "w", encoding="utf-8") as fh:
            json.dump(report, fh, indent=1)
    return report
