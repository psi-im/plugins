#!/usr/bin/env python3
"""Export the locked plugin SDK inputs for Linux CI and official packaging."""
import json
import re

with open("dependencies.lock.json", encoding="utf-8") as source:
    lock = json.load(source)
if lock["schema_version"] != 1:
    raise SystemExit("Unsupported dependency lock schema")
if lock["psi"]["repository"] != "psi-im/psi" or lock["qca"]["repository"] != "psi-im/qca":
    raise SystemExit("Unexpected dependency repository")
for project in ("psi", "qca"):
    if not re.fullmatch(r"[0-9a-f]{40}", lock[project]["commit"]):
        raise SystemExit(f"Invalid {project} commit")
if not re.fullmatch(r"v3\.[0-9]+\.[0-9]+", lock["qca"]["tag"]):
    raise SystemExit("Invalid QCA tag")
if not re.fullmatch(r"6\.12\.[0-9]+", lock["qt"]["modern"]):
    raise SystemExit("Invalid Qt version")
for key, value in (
    ("QT_VERSION", lock["qt"]["modern"]),
    ("PSI_API_PIN", lock["psi"]["commit"]),
    ("QCA_TAG", lock["qca"]["tag"]),
    ("QCA_COMMIT", lock["qca"]["commit"]),
):
    print(f"{key}={value}")
