#!/usr/bin/env python3
"""Regenerate the fixed qfastgh plugin UUID.

The UUID is written to two places so both the plugin metadata and the C++
code agree:

* ``metadata.json``  -> ``"Uuid"``
* ``qfastghuuid.h``  -> ``qfastgh::kPluginUuid``

Run from anywhere:

    python scripts/regenerate_uuid.py

Use ``--uuid`` to pin a specific value (must be a valid UUID string).
"""

from __future__ import annotations

import argparse
import json
import uuid
from pathlib import Path

PLUGIN_DIR = Path(__file__).resolve().parent.parent
METADATA_FILE = PLUGIN_DIR / "metadata.json"
UUID_HEADER = PLUGIN_DIR / "qfastghuuid.h"

HEADER_TEMPLATE = """/**
 * @file qfastghuuid.h
 * @brief qfastgh 的固定插件 UUID。
 *
 * 本文件由 scripts/regenerate_uuid.py 生成；请勿手工修改，
 * 重新生成会同时更新 metadata.json 与这里。
 *
 * @author ClassToolsLab
 *
 * Copyright 2025-2026 ClassToolsLab
 */
#ifndef QFASTGHUUID_H
#define QFASTGHUUID_H

namespace qfastgh {{
inline constexpr auto kPluginUuid = "{uuid}";
}}

#endif // QFASTGHUUID_H
"""


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--uuid",
        default="",
        help="use this UUID instead of generating a random one",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.uuid:
        value = str(uuid.UUID(args.uuid))
    else:
        value = str(uuid.uuid4())

    if METADATA_FILE.exists():
        data = json.loads(METADATA_FILE.read_text(encoding="utf-8"))
    else:
        data = {"Name": "qfastgh"}
    data["Uuid"] = value
    METADATA_FILE.write_text(
        json.dumps(data, ensure_ascii=False, indent=4) + "\n", encoding="utf-8"
    )
    UUID_HEADER.write_text(HEADER_TEMPLATE.format(uuid=value), encoding="utf-8")

    print(f"qfastgh uuid -> {value}")
    print(f"updated {METADATA_FILE}")
    print(f"updated {UUID_HEADER}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
