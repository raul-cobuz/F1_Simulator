#!/usr/bin/env python3
"""Regenerate the same tree instances as the full Monza scenery export."""
from generate_extra_assets import SCENE_COORDS, clean_pine_forest


def main():
    boxes = SCENE_COORDS["aabb"]
    avoid = [boxes[name] for name in ("containers", "tower") if name in boxes]
    clean_pine_forest(extra_avoid_boxes=avoid + boxes.get("billboard_segments", []))


if __name__ == "__main__":
    main()
