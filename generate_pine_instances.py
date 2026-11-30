#!/usr/bin/env python3
"""Recover per-tree positions from the merged pine_forest.obj so the single
pine_tree.obj can be drawn with glDrawElementsInstanced, filtering out any
positions that overlap with the track, grandstand, pit building, or props."""
import json
import math
from pathlib import Path

OUT = Path(__file__).resolve().parent / "models" / "f1_circuit"


def _in_box_xz(x, z, box, margin=0.0):
    return (box["min"][0] - margin <= x <= box["max"][0] + margin and
            box["min"][2] - margin <= z <= box["max"][2] + margin)


def main():
    coords = json.loads((OUT / "scene_coords.json").read_text())
    aabbs = coords.get("aabb", {})
    avoid_boxes = []
    for key in ("grandstand", "pit_building", "start_bridge", "containers", "tower"):
        if key in aabbs:
            avoid_boxes.append(aabbs[key])
    for seg in aabbs.get("billboard_segments", []):
        avoid_boxes.append(seg)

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

    positions = []
    for cx, cz, _ in clusters:
        if any(_in_box_xz(cx, cz, box, margin=3.5) for box in avoid_boxes):
            continue
        positions.append([round(cx, 4), round(cz, 4)])

    (OUT / "pine_instances.json").write_text(
        json.dumps({"instances": positions}, separators=(",", ":"))
    )
    print(f"wrote pine_instances.json ({len(positions)} trees from {len(ground)} ground verts)")


if __name__ == "__main__":
    main()
