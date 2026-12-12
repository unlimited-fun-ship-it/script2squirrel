#!/usr/bin/env python3
"""Format profiles and shared parser token sets.

Profiles are metadata from profiles/*.json. The base condition-head set is the
classic RTW/REX parser set; profiles add their own condition heads so that
unknown RR/REX conditions inside if/monitor blocks are parsed as conditions
instead of commands.
"""
from __future__ import annotations

import json
from dataclasses import dataclass, field
from pathlib import Path
from typing import Iterable

PROFILES_DIR = Path(__file__).resolve().with_name("profiles")

# Classic RTW/REX condition heads.
BASE_CONDITION_HEADS = {
    "factiontype", "factionisalive", "i_comparecounter", "i_counter", "trait",
    "attribute", "isalive", "i_settlementowner", "settlementname", "i_buildingexists",
    "i_buildingqueued", "i_unitcount", "i_characterlocal", "i_inbattle", "i_wonbattle",
    "i_capture", "i_ismarried", "i_femalerecord", "i_agent", "i_network", "i_culture",
    "i_faction", "i_settlementlevel", "i_region", "i_leader", "i_senate", "i_loyalty",
    "i_turnnumber", "i_year", "i_season", "i_isfactionalive", "career", "militaryservice",
    "i_hasancillary", "i_hasoffice", "i_issettlementowner", "i_isally", "i_war",
    "diplomacy", "i_treasury", "i_numunits", "i_numbuildings", "i_army", "i_navy",
    "i_trait", "i_ancillary", "i_eventcounter", "test", "not", "and", "or",
    "i_isplayerturn", "i_treasury", "i_settlementowner", "settlementbuildingexists",
}


@dataclass(frozen=True)
class Profile:
    id: str
    label: str
    family: str
    version: str
    parse: bool
    emit: bool
    status: str
    requires_data: tuple[str, ...] = ()
    condition_heads: tuple[str, ...] = ()
    notes: str = ""

    def parser_condition_heads(self) -> set[str]:
        return set(BASE_CONDITION_HEADS) | {h.lower() for h in self.condition_heads}


def load_profiles(directory: Path | None = None) -> dict[str, Profile]:
    directory = Path(directory) if directory else PROFILES_DIR
    profiles: dict[str, Profile] = {}
    for path in sorted(directory.glob("*.json")):
        data = json.loads(path.read_text(encoding="utf-8"))
        profile = Profile(
            id=data["id"],
            label=data["label"],
            family=data["family"],
            version=str(data["version"]),
            parse=bool(data["parse"]),
            emit=bool(data["emit"]),
            status=data["status"],
            requires_data=tuple(data.get("requires_data", [])),
            condition_heads=tuple(data.get("condition_heads", [])),
            notes=data.get("notes", ""),
        )
        profiles[profile.id] = profile
    return profiles


def get_profile(profile_id: str, directory: Path | None = None) -> Profile:
    profiles = load_profiles(directory)
    try:
        return profiles[profile_id]
    except KeyError:
        raise KeyError(f"unknown profile {profile_id!r}; known: {', '.join(sorted(profiles))}")
