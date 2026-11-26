# Poly Haven → OpenGL Asset Pipeline

**Purpose**: Download 3D models and textures from Poly Haven, convert them to OpenGL-compatible format (OBJ + MTL + PNG), and integrate directly into `models/f1_circuit/` for use with `Model3D` / `tiny_obj_loader`.

---

## Prerequisites

| Tool | Install Command | Verify |
|------|-----------------|--------|
| `npx` | `npm install -g npx` | `npx --version` |
| `uvx` | `pip install uv` | `uvx --version` |
| `blender` | Download from blender.org or `sudo apt install blender` | `blender --version` |

The `opencode.json` in the repo root configures two MCP servers:
- `polyhaven` → `npx -y polyhaven-mcp`
- `blender` → `uvx blender-mcp`

---

## Workflow

### 1. Find & Download Asset from Poly Haven

Use the `polyhaven` MCP to search and download:

```bash
# Search for assets (e.g., trees, barriers, grandstands, asphalt textures)
# polyhaven.search_assets(query="tree", type="models", categories=["nature"])

# Download model + textures at 1k/2k resolution
# polyhaven.download_asset(asset_id="...", resolution="1k", file_format="glb")
```

Downloaded files go to `~/.cache/polyhaven/` by default.

### 2. Convert with `tools/convert_asset_to_opengl.py`

```bash
cd /home/raul/Desktop/PG_lab/OpenGL\ Project\ Core
blender --background --python tools/convert_asset_to_opengl.py -- \
  <input_file> <output_dir> <base_name>
```

**Arguments**:
- `<input_file>`: Path to `.glb`, `.gltf`, `.fbx`, or `.blend` (from Poly Haven cache)
- `<output_dir>`: Target directory (e.g., `models/f1_circuit/`)
- `<base_name>`: Base name for output files (e.g., `oak_tree`, `concrete_barrier`)

**What the script does**:
1. Imports the asset (GLB/GLTF/FBX/BLEND)
2. Applies all transforms (`Ctrl+A` → Location, Rotation, Scale)
3. **Decimates dense meshes** (>25k verts → ratio 0.3) before join/triangulate
4. Triangulates geometry (beauty quad/ngon method)
5. **Separates by material** (`Mesh → Separate → By Material`) so each output `.obj` has **exactly one material**
6. Extracts diffuse (`Base Color`) and specular/inverted-roughness (`Specular`/`Roughness`) textures
7. Resizes both to **1024×1024 PNG** (power of 2)
8. Writes clean `.mtl` referencing **only the PNG filename** (no folder paths)
9. Exports `.obj` with `mtllib` and `usemtl` matching the material name

**Output per material**:
```
models/f1_circuit/
├── oak_tree_mat0.obj
├── oak_tree_mat0.mtl
├── oak_tree_mat0_diffuse.png
├── oak_tree_mat0_specular.png
├── oak_tree_mat1.obj
├── oak_tree_mat1.mtl
├── oak_tree_mat1_diffuse.png
└── oak_tree_mat1_specular.png
```

### 3. Register in `scene_coords.json` (if needed)

For circuit assets (barriers, buildings, props), add AABB entries to `models/f1_circuit/scene_coords.json`:

```json
"aabb": {
  "barriers": { "min": [...], "max": [...] },
  "my_new_asset": { "min": [x,y,z], "max": [x,y,z] }
}
```

Then rebuild the path/loader:
```bash
python3 generate_f1_scene.py   # or generate_extra_assets.py for scenery
```

### 4. Use in C++ Loader

```cpp
auto asset = std::make_unique<SceneAsset>();
asset->name = "oak_tree_mat0";
asset->model.LoadModel("models/f1_circuit/oak_tree_mat0.obj");
// Draw in both shadow + lit passes
drawDepth(asset->model, transform);
drawLit(asset->model, transform, accentColor, accentMix);
```

---

## Texture Conventions

| Slot | Poly Haven Source | OpenGL Use | MTL Key |
|------|-------------------|------------|---------|
| Diffuse / Albedo | `map_Kd` | Base color | `map_Kd` |
| Specular | Inverted Roughness (`1 - roughness`) or metalness | Specular highlight | `map_Ks` |
| Normal | (Optional) | Not used by current shader | — |
| Displacement | (Optional) | Not used | — |

**Resolution**: Always **1024×1024** (or 2048×2048 for hero assets). Power of 2 required for mipmaps.

---

## Vegetation / Low-Poly Guidelines

**Do NOT** import high-poly vegetation (100k+ verts with needles/leaves as geometry) from Poly Haven and convert directly — it will:
- Explode RAM in Blender during import/join/triangulate
- Produce massive OBJs that tank OpenGL draw performance

**Instead**:
1. **Prefer textures + simple geometry**: Download 1k/2k bark/leaf textures from Poly Haven, build low-poly trees procedurally in `generate_f1_scene.py` (trunk cylinder + 3–4 foliage cones, ~150 tris/tree, 1 material)
2. **If using Poly Haven tree models**: Run through `tools/convert_asset_to_opengl.py` — it auto-decimates at >25k verts (ratio 0.3), but result may still be heavy. Consider manual retopo or alpha-cutout billboards instead.
3. **Placement**: Keep vegetation outside track limits, runoff zones, and AABB colliders. Use `build_nodes()` offsets from track centerline + jitter.
4. **Single draw call**: Combine all low-poly pines into ONE mesh (`pine_forest.obj`) with one material to minimize draw calls.

---

## Example: Add a Tree Asset (Low-Poly Procedural)

```bash
# 1. Download bark/leaf textures from Poly Haven (1k PNG)
# polyhaven.download_asset(asset_id="pine_bark", resolution="1k", file_format="png", maps=["diff", "rough"])

# 2. Build low-poly pines in generate_f1_scene.py:
#    - Trunk: cylinder (8 segments, h=4m, r=0.15m)
#    - Foliage: 3 stacked cones (r=1.2→0.6m, h=1.5m each, 8 segments)
#    - UV: box-projected, single 1024² atlas (bark + needles)
#    - Output: pine_forest.obj (1 material, ~5000 tris for 30 trees)

# 3. Place along track using build_nodes() with outer offset
# 4. Register AABB in scene_coords.json
```

---

## Example: Add a Texture (Asphalt, Concrete)

For pure textures (no model), download the maps and convert to 1024² PNG:

```bash
# Download diffuse + roughness from Poly Haven
# polyhaven.download_asset(asset_id="asphalt_01", resolution="1k", file_format="png", maps=["diff", "rough"])

# Resize & rename to match MTL expectations
# Place directly in models/f1_circuit/ as:
#   asphalt_diffuse.png
#   asphalt_specular.png  (inverted roughness)
```

---

## Troubleshooting

| Issue | Fix |
|-------|-----|
| `ModuleNotFoundError: bpy` | Run script with `blender --background --python ...` not `python3 ...` |
| Textures not found in MTL | Ensure `.png` files are in same folder as `.obj` and `.mtl` references only filename |
| UVs missing after import | Check Poly Haven asset includes UVs; script preserves UVs on export |
| Too many triangles | Source asset is high-poly; script auto-decimates at >25k verts (ratio 0.3) |
| Material count mismatch | Script separates **by material** — one `.obj` per material is intentional |

---

## File Locations

| File | Purpose |
|------|---------|
| `opencode.json` | MCP server config for polyhaven + blender |
| `tools/convert_asset_to_opengl.py` | Blender conversion script (auto-decimates >25k verts) |
| `models/f1_circuit/` | Output directory for converted assets |
| `generate_f1_scene.py` / `generate_extra_assets.py` | Procedural placement + AABB generation |

---

## Quick Reference Commands

```bash
# Convert single asset (auto-decimates if >25k verts)
blender --background --python tools/convert_asset_to_opengl.py -- \
  ~/.cache/polyhaven/my_asset.glb models/f1_circuit/ my_asset

# Verify OBJ/MTL/PNG output
ls -la models/f1_circuit/my_asset*

# Test load in app
./opengl_app
```