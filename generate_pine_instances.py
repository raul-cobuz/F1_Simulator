#!/usr/bin/env python3
"""Regenerate the same tree instances as the full Monza scenery export."""
from generate_extra_assets import SCENE_COORDS, write_pine_instances


def main():
    boxes = SCENE_COORDS["aabb"]
    avoid = [boxes[name] for name in ("containers", "tower") if name in boxes]
    write_pine_instances(extra_avoid_boxes=avoid + boxes.get("billboard_segments", []))


if __name__ == "__main__":
    main()
