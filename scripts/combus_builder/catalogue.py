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
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Any

from .canon.channels import ChannelConflictError, ChannelError, validate_channel
from .parser import CONFIG_EXTENSIONS, is_catalogue_path, parse_yaml_file

CATALOGUE_PARTS = ("core", "config", "combus", "channels")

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


# EOF catalogue.py
