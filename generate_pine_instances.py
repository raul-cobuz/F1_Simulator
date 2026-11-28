#!/usr/bin/env python3
"""Recover per-tree positions from the merged pine_forest.obj so the single
pine_tree.obj can be drawn with glDrawElementsInstanced.
Trunk base rings sit on y=0; cluster those vertices by XZ distance."""
import json
import math
from pathlib import Path

OUT = Path(__file__).resolve().parent / "models" / "f1_circuit"


def main():
    ground = []
    with open(OUT / "pine_forest.obj") as f:
        for line in f:
            if not line.startswith("v "):
                continue
            _, x, y, z = line.split()
            x, y, z = float(x), float(y), float(z)
            if abs(y) < 1e-6:
                ground.append((x, z))

    clusters = []
    for x, z in ground:
        for cluster in clusters:
            cx, cz, count = cluster
            if math.hypot(x - cx, z - cz) < 1.0:
                cluster[0] = (cx * count + x) / (count + 1)
                cluster[1] = (cz * count + z) / (count + 1)
                cluster[2] = count + 1
                break
        else:
            clusters.append([x, z, 1])

    positions = [[round(cx, 4), round(cz, 4)] for cx, cz, _ in clusters]
    (OUT / "pine_instances.json").write_text(
        json.dumps({"instances": positions}, separators=(",", ":"))
    )
    print(f"wrote pine_instances.json ({len(positions)} trees from {len(ground)} ground verts)")


if __name__ == "__main__":
    main()
