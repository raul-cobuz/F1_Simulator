#!/usr/bin/env python3
"""
Convert 3D assets (GLB, GLTF, FBX, BLEND) to OpenGL-compatible OBJ + MTL + PNG textures.
Usage: blender --background --python tools/convert_asset_to_opengl.py -- <input_file> <output_dir> <base_name>

Each output mesh gets ONE material. Textures are resized to 1024x1024 PNG (power of 2).
MTL files reference only the PNG filename (no paths).
"""
import sys
import os
import bpy
import math
from pathlib import Path

MAX_VERTS = 25000

def parse_args():
    """Parse arguments after '--' separator."""
    argv = sys.argv
    if "--" not in argv:
        return None, None, None
    idx = argv.index("--")
    args = argv[idx + 1:]
    if len(args) < 3:
        print("Usage: blender --background --python convert_asset_to_opengl.py -- <input_file> <output_dir> <base_name>")
        sys.exit(1)
    return args[0], args[1], args[2]

def clear_scene():
    """Remove all objects, meshes, materials, textures, images."""
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete()
    for block in bpy.data.meshes:
        if block.users == 0:
            bpy.data.meshes.remove(block)
    for block in bpy.data.materials:
        if block.users == 0:
            bpy.data.materials.remove(block)
    for block in bpy.data.images:
        if block.users == 0:
            bpy.data.images.remove(block)

def import_asset(input_path):
    """Import GLB, GLTF, FBX, or BLEND file. Returns list of mesh objects."""
    ext = Path(input_path).suffix.lower()
    
    # Record existing mesh objects
    existing_meshes = set(obj.name for obj in bpy.data.objects if obj.type == 'MESH')
    
    bpy.ops.object.select_all(action='DESELECT')
    
    if ext in ('.glb', '.gltf'):
        bpy.ops.import_scene.gltf(filepath=input_path)
    elif ext == '.fbx':
        bpy.ops.import_scene.fbx(filepath=input_path)
    elif ext == '.blend':
        with bpy.data.libraries.load(input_path, link=False) as (data_from, data_to):
            data_to.objects = [name for name in data_from.objects if name]
        for obj in data_to.objects:
            if obj:
                bpy.context.collection.objects.link(obj)
    else:
        raise ValueError(f"Unsupported format: {ext}")
    
    # Return only NEW mesh objects created by import
    new_meshes = []
    for obj in bpy.data.objects:
        if obj.type == 'MESH' and obj.name not in existing_meshes:
            new_meshes.append(obj)
    
    # Select them for later operations
    bpy.ops.object.select_all(action='DESELECT')
    for m in new_meshes:
        m.select_set(True)
    
    return new_meshes

def apply_transforms(obj):
    """Apply location, rotation, scale (Ctrl+A)."""
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

def decimate_if_dense(obj):
    """Apply DECIMATE modifier if vertex count exceeds MAX_VERTS."""
    vert_count = len(obj.data.vertices)
    if vert_count > MAX_VERTS:
        ratio = min(1.0, MAX_VERTS / vert_count)
        mod = obj.modifiers.new(name="Decimate", type='DECIMATE')
        mod.ratio = ratio
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.modifier_apply(modifier=mod.name)
        print(f"Decimated {obj.name}: {vert_count} -> {int(vert_count * ratio)} verts (ratio={ratio:.3f})")

def triangulate_mesh(obj):
    """Add and apply triangulate modifier."""
    mod = obj.modifiers.new(name="Triangulate", type='TRIANGULATE')
    mod.quad_method = 'BEAUTY'
    mod.ngon_method = 'BEAUTY'
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.modifier_apply(modifier=mod.name)

def separate_by_material(obj):
    """Separate mesh by material (By Material). Returns list of new objects."""
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.separate(type='MATERIAL')
    bpy.ops.object.mode_set(mode='OBJECT')
    # Return only the newly separated mesh objects
    return [o for o in bpy.context.selected_objects if o.type == 'MESH']

def create_clean_material(mat_name, output_dir):
    """Create a clean material with diffuse and specular texture nodes."""
    mat = bpy.data.materials.new(name=f"mat_{mat_name}")
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    links = mat.node_tree.links
    nodes.clear()

    output = nodes.new('ShaderNodeOutputMaterial')
    output.location = (400, 0)

    bsdf = nodes.new('ShaderNodeBsdfPrincipled')
    bsdf.location = (0, 0)
    links.new(bsdf.outputs['BSDF'], output.inputs['Surface'])

    # Diffuse texture node
    tex_diff = nodes.new('ShaderNodeTexImage')
    tex_diff.location = (-300, 100)
    tex_diff.label = "Diffuse"
    diff_img = bpy.data.images.new(
        name=f"{mat_name}_diffuse", width=1024, height=1024, alpha=False
    )
    diff_img.generated_color = (0.5, 0.5, 0.5, 1.0)
    diff_img.file_format = 'PNG'
    diff_img.filepath_raw = str(Path(output_dir) / f"{mat_name}_diffuse.png")
    diff_img.save()  # Save placeholder to disk
    tex_diff.image = diff_img
    links.new(tex_diff.outputs['Color'], bsdf.inputs['Base Color'])

    # Specular texture node (connect to Specular IOR Level if available)
    tex_spec = nodes.new('ShaderNodeTexImage')
    tex_spec.location = (-300, -100)
    tex_spec.label = "Specular"
    spec_img = bpy.data.images.new(
        name=f"{mat_name}_specular", width=1024, height=1024, alpha=False
    )
    spec_img.generated_color = (0.2, 0.2, 0.2, 1.0)
    spec_img.file_format = 'PNG'
    spec_img.filepath_raw = str(Path(output_dir) / f"{mat_name}_specular.png")
    spec_img.save()  # Save placeholder to disk
    tex_spec.image = spec_img
    
    # Try to connect to specular input
    for sock_name in ('Specular', 'Specular IOR Level', 'Specular Tint'):
        if sock_name in bsdf.inputs:
            links.new(tex_spec.outputs['Color'], bsdf.inputs[sock_name])
            break

    return mat, diff_img, spec_img

def extract_textures_from_original(obj, output_dir, mat_name):
    """Extract diffuse/specular textures from original object's materials."""
    diffuse_fn = None
    specular_fn = None
    
    for mat_slot in obj.material_slots:
        mat = mat_slot.material
        if not mat or not mat.use_nodes:
            continue
        
        for node in mat.node_tree.nodes:
            if node.type != 'TEX_IMAGE' or not node.image:
                continue
            
            img = node.image
            # Determine type by socket connections
            is_diffuse = False
            is_specular = False
            for out in node.outputs:
                for link in out.links:
                    if link.to_node.type == 'BSDF_PRINCIPLED':
                        sock_name = link.to_socket.name
                        if sock_name in ('Base Color', 'Diffuse Color'):
                            is_diffuse = True
                        elif sock_name in ('Specular', 'Specular IOR Level', 'Specular Tint', 'Roughness'):
                            is_specular = True
            
            if is_diffuse:
                diffuse_fn = save_texture_as_png(img, output_dir, f"{mat_name}_diffuse")
            elif is_specular:
                specular_fn = save_texture_as_png(img, output_dir, f"{mat_name}_specular")
    
    return diffuse_fn, specular_fn

def save_texture_as_png(blender_image, output_dir, base_name):
    """Resize and save Blender image as 1024x1024 PNG. Returns filename."""
    out_path = Path(output_dir) / f"{base_name}.png"
    # Create a copy to avoid modifying the original
    img_copy = blender_image.copy()
    img_copy.scale(1024, 1024)
    img_copy.file_format = 'PNG'
    img_copy.filepath_raw = str(out_path)
    img_copy.save()
    # Remove the copy
    bpy.data.images.remove(img_copy)
    return out_path.name

def write_clean_mtl(output_dir, mat_name, diffuse_fn, specular_fn):
    """Write clean MTL with only PNG filenames (no paths)."""
    mtl_path = Path(output_dir) / f"{mat_name}.mtl"
    with open(mtl_path, 'w') as f:
        f.write(f"# Generated by convert_asset_to_opengl.py\n")
        f.write(f"newmtl mat_{mat_name}\n")
        f.write(f"Ns 32.0\n")
        f.write(f"Ka 1.0 1.0 1.0\n")
        f.write(f"Kd 0.8 0.8 0.8\n")
        f.write(f"Ks 0.2 0.2 0.2\n")
        f.write(f"Ke 0.0 0.0 0.0\n")
        f.write(f"Ni 1.0\n")
        f.write(f"d 1.0\n")
        f.write(f"illum 2\n")
        if diffuse_fn:
            f.write(f"map_Kd {diffuse_fn}\n")
        if specular_fn:
            f.write(f"map_Ks {specular_fn}\n")

def export_obj_clean(obj, output_dir, mat_name):
    """Export single object as OBJ with clean material reference."""
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj

    obj_path = Path(output_dir) / f"{mat_name}.obj"
    bpy.ops.wm.obj_export(
        filepath=str(obj_path),
        export_selected_objects=True,
        export_uv=True,
        export_normals=True,
        export_materials=True,
        export_triangulated_mesh=True,
        apply_modifiers=False,
        forward_axis='NEGATIVE_Z',
        up_axis='Y',
    )

    # Fix OBJ to use our clean material name
    text = obj_path.read_text()
    # Replace any usemtl with our standard name
    lines = text.split('\n')
    new_lines = []
    for line in lines:
        if line.startswith('usemtl '):
            new_lines.append(f"usemtl mat_{mat_name}")
        elif line.startswith('mtllib '):
            new_lines.append(f"mtllib {mat_name}.mtl")
        else:
            new_lines.append(line)
    obj_path.write_text('\n'.join(new_lines))

def process_asset(input_file, output_dir, base_name):
    """Main conversion pipeline."""
    output_dir = Path(output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    clear_scene()

    # Import
    meshes = import_asset(input_file)
    if not meshes:
        print(f"No meshes found in {input_file}")
        return

    # Decimate dense meshes BEFORE joining (avoids exploding vertex count)
    for m in meshes:
        decimate_if_dense(m)

    # Join all imported meshes into one
    if len(meshes) > 1:
        bpy.ops.object.select_all(action='DESELECT')
        for m in meshes:
            m.select_set(True)
        bpy.context.view_layer.objects.active = meshes[0]
        bpy.ops.object.join()
        obj = bpy.context.active_object
    else:
        obj = meshes[0]
    
    obj.name = base_name

    # Apply transforms
    apply_transforms(obj)

    # Triangulate
    triangulate_mesh(obj)

    # Decimate after triangulation if still too dense
    decimate_if_dense(obj)

    # Separate by material
    separated = separate_by_material(obj)
    if not separated:
        separated = [obj]

    # Process each material-separated mesh
    for i, sep_obj in enumerate(separated):
        decimate_if_dense(sep_obj)
        mat_name = f"{base_name}_mat{i}" if len(separated) > 1 else base_name
        sep_obj.name = mat_name

        # Extract textures from original materials before we replace them
        diffuse_fn, specular_fn = extract_textures_from_original(sep_obj, output_dir, mat_name)

        # Create clean material with our texture slots
        clean_mat, diff_img, spec_img = create_clean_material(mat_name, output_dir)
        sep_obj.data.materials.clear()
        sep_obj.data.materials.append(clean_mat)

        # If we extracted textures, use them instead of placeholders
        if diffuse_fn:
            diff_img.filepath_raw = str(Path(output_dir) / diffuse_fn)
            diff_img.reload()
        if specular_fn:
            spec_img.filepath_raw = str(Path(output_dir) / specular_fn)
            spec_img.reload()

        # Write clean MTL
        write_clean_mtl(output_dir, mat_name, diffuse_fn, specular_fn)

        # Export OBJ
        export_obj_clean(sep_obj, output_dir, mat_name)

    print(f"Done: {len(separated)} mesh(es) exported to {output_dir}")

if __name__ == "__main__":
    input_file, output_dir, base_name = parse_args()
    if not input_file:
        sys.exit(1)
    process_asset(input_file, output_dir, base_name)