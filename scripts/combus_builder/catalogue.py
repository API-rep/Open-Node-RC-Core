#!/usr/bin/env python3
"""
combus_builder/catalogue.py — the catalogue of BASE channel models.

A model is the COMPLETE definition of a BASE channel (name, type, safe value, zeroAt,
theme, label), written once in `core/config/combus/channels/`.  A machine type picks its
models in the `base` section of its `.mtype`, a coupler in the `base` section of
`<name>/<name>.coupler`: a choice redefines nothing, it names a model (and, for a
coupler, gives the `nodeDirection`).

The catalogue is read APART, like the couplers: discovery never enters it, and only
the models picked by the node enter its ComBus.  See doc/WIP - Common channels.md.

A PACK groups models of the catalogue, taken or left whole (`- set: <name>` in a `base`
section): one pack per file, `core/config/combus/sets/<name>.cbset`, the name of the file
being its id.  A pack redefines nothing; it may give the default `nodeDirection` of its
channels on a coupler.  See doc/WIP - Light rework.md, §3 decies.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Any

import yaml

from .canon.channels import ChannelConflictError, ChannelError, validate_channel
from .parser import CONFIG_EXTENSIONS, is_catalogue_path, parse_yaml_file

CATALOGUE_PARTS = ("core", "config", "combus", "channels")
PACKS_PARTS     = ("core", "config", "combus", "sets")
PACK_EXTENSION  = ".cbset"

# The fields of a pack file.
PACK_FIELDS = ("infoName", "nodeDirection", "channels")

# What belongs to the USE of a channel, never to a model: a model is a validated, stable BASE.
USE_FIELDS = ("candidate", "requires", "nodeDirection", "boardDirection", "direction", "safeAtInit")

# What a choice may not redefine: it is the model's.
MODEL_FIELDS = ("type", "value", "zeroAt", "theme", "infoName")


class CatalogueError(ChannelError):
    """A model of the catalogue is invalid, or a choice names a model that does not exist."""


@dataclass(frozen=True)
class Model:
    """One model of the catalogue: its id, the file it is written in, its raw definition."""
    id: str
    path: Path
    raw: dict[str, Any]


def catalogue_folder(buildroot: Path) -> Path:
    """core/config/combus/channels/ under the build root."""
    return Path(buildroot).joinpath(*CATALOGUE_PARTS)


def load_catalogue(buildroot: Path) -> dict[str, Model]:
    """Read the catalogue apart.  {} when the folder does not exist.

    Refused (CatalogueError, ChannelError): a field that belongs to the use of a channel
    (candidate, requires, a direction, safeAtInit), a scope other than BASE, an invalid
    definition; the same id in two files (ChannelConflictError).
    """
    folder = catalogue_folder(buildroot)
    models: dict[str, Model] = {}
    if not folder.is_dir():
        return models
    for path in sorted(p for p in folder.rglob("*") if p.suffix.lower() in CONFIG_EXTENSIONS):
        _path, _label, doc = parse_yaml_file(path)
        section = doc.get("channels") if isinstance(doc, dict) else None
        if section is None:
            continue
        if not isinstance(section, list):
            raise CatalogueError(f"{path}: `channels:` must be a list of models")
        for index, raw in enumerate(section):
            if not isinstance(raw, dict) or not isinstance(raw.get("id"), str):
                raise CatalogueError(f"{path}: model #{index} must be a mapping with an `id`")
            cid = raw["id"]
            for field in USE_FIELDS:
                if field in raw:
                    raise CatalogueError(
                        f"{path}: model {cid!r}: `{field}` belongs to the use of a channel, not to a model "
                        f"(a model is a validated BASE channel; its direction is written by a coupler)")
            if raw.get("scope") != "BASE":
                raise CatalogueError(f"{path}: model {cid!r}: a model is a BASE channel, got scope={raw.get('scope')!r}")
            validate_channel(path, raw, index)
            if cid in models:
                raise ChannelConflictError(cid, models[cid].path, path, models[cid].raw, raw)
            models[cid] = Model(cid, path, dict(raw))
    return models


def check_no_local_base(documents) -> None:
    """Refuse a BASE channel written outside the catalogue, unless it is a candidate.

    A BASE channel is a model of the catalogue, picked by the .mtype of a type or the
    descriptor of a coupler; one on trial stays a local definition (`candidate: true`).
    `documents` are parsed documents (path, label, content); those of the catalogue are skipped.
    """
    for path, _label, doc in documents:
        if is_catalogue_path(path) or not isinstance(doc, dict) or not isinstance(doc.get("channels"), list):
            continue
        for raw in doc["channels"]:
            if isinstance(raw, dict) and raw.get("scope") == "BASE" and not raw.get("candidate"):
                raise CatalogueError(
                    f"{path}: channel {raw.get('id')!r} is BASE: a BASE channel is a model of the catalogue "
                    f"(core/config/combus/channels/), picked in the .mtype of the type or the .coupler of the coupler; "
                    f"a channel on trial is `candidate: true`")


def picked_documents(buildroot: Path, picks: list[tuple[str, dict[str, Any]]]) -> list[tuple[Path, str, Any]]:
    """The models picked, as parsed documents the pipeline reads like any `.cb`.

    `picks` is [(model id, parameters of the use)]: the parameters (a coupler's
    `nodeDirection`) are added to the definition of the model.  The document keeps the
    catalogue file as its source.  CatalogueError for a name the catalogue does not have.
    """
    if not picks:
        return []
    catalogue = load_catalogue(buildroot)
    documents: list[tuple[Path, str, Any]] = []
    for name, params in picks:
        model = catalogue.get(name)
        if model is None:
            raise CatalogueError(f"model {name!r} is not in the catalogue ({catalogue_folder(buildroot)})")
        raw = dict(model.raw)
        raw.update(params)
        documents.append((model.path, "channel_def", {"channels": [raw]}))
    return documents


# =============================================================================
# PACKS
# =============================================================================

@dataclass(frozen=True)
class Pack:
    """One pack: its id (the name of its file), its file, its models in order, its default direction."""
    id: str
    path: Path
    channels: tuple[str, ...]
    node_direction: str | None = None


def packs_folder(buildroot: Path) -> Path:
    """core/config/combus/sets/ under the build root."""
    return Path(buildroot).joinpath(*PACKS_PARTS)


def load_pack(buildroot: Path, name: str) -> Pack:
    """Read the pack `name`: core/config/combus/sets/<name>.cbset.

    Refused (CatalogueError): a pack that does not exist, a file that is not a mapping, a field
    that is not a field of a pack (two packs in one file: `sets:` or `id:`), `channels` missing,
    empty, not a list of names, or with a name twice, a model the catalogue does not have.
    """
    path = packs_folder(buildroot) / f"{name}{PACK_EXTENSION}"
    if not path.is_file():
        raise CatalogueError(f"pack {name!r} does not exist (no {path})")

    data = yaml.safe_load(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise CatalogueError(f"{path.name}: a pack is a mapping (infoName, nodeDirection, channels)")

    unknown = sorted(set(data) - set(PACK_FIELDS))
    if unknown:
        hint = " (one pack per file: the name of the file is its id)" if {"sets", "id"} & set(unknown) else ""
        raise CatalogueError(f"{path.name}: unknown field(s) {unknown}{hint}")

    channels = data.get("channels")
    if not isinstance(channels, list) or not channels or not all(isinstance(c, str) for c in channels):
        raise CatalogueError(f"{path.name}: `channels` is a non-empty list of model names")
    if len(set(channels)) != len(channels):
        twice = sorted({c for c in channels if channels.count(c) > 1})
        raise CatalogueError(f"{path.name}: model(s) {twice} listed twice")

    catalogue = load_catalogue(buildroot)
    missing = [c for c in channels if c not in catalogue]
    if missing:
        raise CatalogueError(f"{path.name}: model(s) {missing} not in the catalogue ({catalogue_folder(buildroot)})")

    direction = data.get("nodeDirection")
    if direction is not None and not isinstance(direction, str):
        raise CatalogueError(f"{path.name}: `nodeDirection` is a direction name")

    return Pack(name, path, tuple(channels), direction)


# EOF catalogue.py
