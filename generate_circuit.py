"""Generate circuit-specific assets from a catalog entry and closed lon/lat outline."""
import argparse
import json
import os
import math
import generate_extra_assets as extras
import generate_f1_scene as scene

def build_billboards(nodes, output, shared, obstacles):
    verts, faces, uvs, boxes = [], [], [], []
    for index in range(32):
        x,y,tx,ty,lx,ly,dist = nodes[index * len(nodes) // 32]
        side = 1 if index % 2 else -1
        offset = side * (scene.BARRIER_OFFSET + scene.runoff(dist, side) + 10)
        bx, bz = x + lx * offset, -(y + ly * offset)
        start = len(verts)
        geometry, polygons, mapping = [], [], []
        extras.add_realistic_billboard(geometry, polygons, mapping, bx, bz,
                                      math.atan2(-side*lx, side*ly), 10, 4, 2.4,
                                      index % 2, index // 2 % 4)
        box = extras.bbox_from_verts(geometry)
        if any(all(box["min"][k] <= other["max"][k] and other["min"][k] <= box["max"][k]
                   for k in (0,2)) for other in obstacles):
            continue
        if any(box["min"][0]-9 <= px <= box["max"][0]+9 and
               box["min"][2]-9 <= -py <= box["max"][2]+9 for px,py,*_ in nodes):
            continue
        verts.extend(geometry)
        uvs.extend(mapping)
        faces.extend([[v + start for v in face] for face in polygons])
        boxes.append(box)
    extras.write_obj("billboards", verts, faces, "billboards", uvs, output)
    prefix = os.path.relpath(shared, output) + "/"
    material = (shared / "billboards.mtl").read_text()
    (output / "billboards.mtl").write_text(material.replace("map_Kd ", "map_Kd " + prefix)
                                           .replace("map_Ks ", "map_Ks " + prefix))
    return boxes


def generate(circuit):
    if circuit["id"] == "monaco":
        import generate_monaco
        return generate_monaco.generate(circuit)
    shared = scene.ROOT / "models/f1_circuit"
    output = scene.ROOT / circuit["scene"]
    if output.resolve() == shared.resolve():
        raise ValueError("Use generate_f1_scene.py for the original Monza scene")
    output.mkdir(parents=True, exist_ok=True)
    scene.OUT = output
    outline = scene.ROOT / "tracks" / (circuit["id"] + "_lonlat.json")
    scene.WAYPOINTS = scene.circuit_waypoints(outline, circuit["length"])
    nodes, length = scene.build_nodes()
    barriers, boxes = scene.build_barriers(nodes)
    poles, heads = scene.build_light_poles(nodes)
    curbs = scene.build_ribbon(nodes, scene.TRACK_HALF, scene.TRACK_HALF + scene.CURB_WIDTH,
                              .03, 8, "curbs", "curbs")
    for obj in [scene.build_track(nodes), curbs, barriers, poles, scene.build_gravel(nodes)]:
        path = output / (obj.name + ".obj")
        scene.export_obj(obj, path)
        scene.finalize_mtl(path, obj.name)
        material = path.with_suffix(".mtl")
        prefix = os.path.relpath(shared, output) + "/"
        material.write_text(material.read_text().replace("map_Kd ", "map_Kd " + prefix)
                            .replace("map_Ks ", "map_Ks " + prefix))
    coords = json.loads((shared / "scene_coords.json").read_text())
    coords.pop("venue_boxes", None)
    coords["aabb"] = {k:v for k,v in coords["aabb"].items() if k in
                      ("pit_building","grandstand","start_bridge","start_bridge_pillars","crowd")}
    obstacles = boxes + [coords["aabb"][key] for key in ("pit_building", "grandstand", "start_bridge")]
    coords["aabb"]["billboard_segments"] = build_billboards(nodes, output, shared, obstacles)
    coords["aabb"]["barrier_segments"] = boxes
    coords["waypoints_gl"] = [scene.to_gl((x,y,0)) for x,y in scene.WAYPOINTS]
    coords["light_heads_gl"] = heads
    coords["track"].update(length=length, drs_zone_gl={
        key: scene.to_gl((*nodes[int(fraction * len(nodes))][:2], 0))
        for key,fraction in zip(("detection","start","end"), circuit["drs"])})
    (output / "scene_coords.json").write_text(json.dumps(coords, separators=(",",":"))+"\n")

if __name__ == "__main__":
    catalog = json.loads((scene.ROOT / "tracks/circuits.json").read_text())
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("id", choices=[c["id"] for c in catalog if "drs" in c])
    selected = parser.parse_args().id
    generate(next(c for c in catalog if c["id"] == selected))
