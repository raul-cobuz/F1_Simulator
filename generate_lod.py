"""Rebuild simplified simulator meshes using the original generators and materials."""
import generate_f1_scene as scene
from generate_extra_assets import build_crowd
from generate_pine_tree import build_tree


def reduced_body():
    body = scene.build_car_body("car_body_low")
    # The generator builds each chassis component from two four-corner rings.
    # Drop small fittings, strakes and wishbones but retain the rear rain LED.
    faces = []
    for start in range(0, len(body.verts), 8):
        part = body.verts[start:start + 8]
        spans = sorted(max(axis) - min(axis) for axis in zip(*part))
        rain_light = all(uv[0] >= .90 and uv[1] >= .90 for uv in body.uvs[start:start + 8])
        if spans[1] >= .16 or rain_light:
            first = start // 8 * 6
            faces.extend(body.faces[first:first + 6])
    body.faces = faces
    scene.export_obj(body, scene.OUT / "car_body_low.obj")


if __name__ == "__main__":
    reduced_body()
    for name, segments in [("wheel_medium", 10), ("wheel_low", 6)]:
        wheel = scene.build_wheel(name, segments)
        scene.export_obj(wheel, scene.OUT / (name + ".obj"))
        path = scene.OUT / (name + ".obj")
        path.write_text(path.read_text().replace("mtllib wheels.mtl", "mtllib wheel_fl.mtl"))
    build_tree("pine_tree_medium", 6)
    build_tree("pine_tree_low", 4)
    build_crowd(low_detail=True)
