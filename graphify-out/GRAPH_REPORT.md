# Graph Report - OpenGL Project Core  (2026-11-26)

## Corpus Check
- 55 files · ~139,313 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 56 file(s) not represented in the graph (top: .mtl 20, .obj 20, .blend 5)
- WARNING: 56 of 111 files seen (50%) have no supported extractor and are missing from this graph entirely. It may look complete while representing only part of the codebase.

## Summary
- 978 nodes · 2555 edges · 54 communities (36 shown, 18 thin omitted)
- Extraction: 98% EXTRACTED · 2% INFERRED · 0% AMBIGUOUS · INFERRED: 39 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Community Hubs (Navigation)
- Standard Library Includes
- SIMD/Intrinsics Headers
- Mesh Rendering System
- Extra Asset Generator
- F1 Scene Generator
- nlohmann JSON Core
- nlohmann JSON Types
- stb_image JPEG Processing
- nlohmann JSON Iterators
- C Standard Library Includes
- stb_image BMP/Format Parsing
- Blender Asset Converter
- stb_image Huffman/Compression
- Camera System
- Main Application Entry
- stb_image PNG/JPEG Loading
- stb_image Huffman/Build
- nlohmann JSON Basic Types
- nlohmann JSON Binary
- nlohmann JSON Exception Handling
- Car State & Physics
- Poly Haven Asset Pipeline
- Window System
- stb_image Transparency/PNG
- nlohmann JSON Value Types
- Track/Spline System
- Asset Initialization
- nlohmann JSON Encoding
- OpenCode/Blender MCP Config
- Scene Coordinates
- Input/Drive Mode Handlers
- nlohmann JSON Number Parsing
- nlohmann JSON Namespace
- nlohmann JSON Scanning
- Render Pipeline
- stb_image GIF Support
- Car Setup Configuration
- nlohmann JSON ADL Serializer
- nlohmann JSON Subtype
- nlohmann JSON Clear/Reset
- nlohmann JSON Position
- nlohmann JSON Get Ref
- Billboard Textures
- Teapot Brick Textures
- Container Textures
- Crowd Textures
- Pine Forest Textures
- Tower Textures
- Tree Textures
- Car Body Texture
- Concrete Texture
- Curb Texture
- Grass Texture

## God Nodes (most connected - your core abstractions)
1. `stbi__get8()` - 40 edges
2. `operator<()` - 39 edges
3. `basic_json()` - 33 edges
4. `json_sax_dom_callback_parser` - 29 edges
5. `stbi__err()` - 25 edges
6. `stbi__load_main()` - 24 edges
7. `CarState` - 23 edges
8. `stbi__rewind()` - 23 edges
9. `main()` - 22 edges
10. `string_t` - 21 edges

## Surprising Connections (you probably didn't know these)
- `Poly Haven OpenGL Asset Pipeline Skill` --references--> `Asphalt Diffuse Texture`  [INFERRED]
  .opencode/skills/polyhaven-opengl-assets/SKILL.md → models/f1_circuit/asphalt.png
- `Poly Haven OpenGL Asset Pipeline Skill` --references--> `Poly Haven Asphalt 02 Diffuse`  [INFERRED]
  .opencode/skills/polyhaven-opengl-assets/SKILL.md → models/f1_circuit/polyhaven_downloads/asphalt_02_diffuse_1k.png
- `Poly Haven OpenGL Asset Pipeline Skill` --references--> `Poly Haven Asphalt Pit Lane Diffuse`  [INFERRED]
  .opencode/skills/polyhaven-opengl-assets/SKILL.md → models/f1_circuit/polyhaven_downloads/asphalt_pit_lane_diffuse_1k.png
- `Poly Haven OpenGL Asset Pipeline Skill` --references--> `Poly Haven Asphalt Track Diffuse`  [INFERRED]
  .opencode/skills/polyhaven-opengl-assets/SKILL.md → models/f1_circuit/polyhaven_downloads/asphalt_track_diffuse_1k.png
- `F1 Simulator Project` --references--> `Poly Haven OpenGL Asset Pipeline Skill`  [INFERRED]
  README.md → .opencode/skills/polyhaven-opengl-assets/SKILL.md

## Import Cycles
- None detected.

## Hyperedges (group relationships)
- **F1 Circuit Texture Set** — texture_asphalt, texture_asphalt_specular, texture_billboards, texture_billboards_specular, texture_car_body, texture_concrete, texture_containers, texture_containers_specular, texture_crowd, texture_crowd_specular, texture_curb, texture_grass, texture_pine_forest, texture_pine_forest_specular, texture_tower, texture_tower_specular, texture_trees, texture_trees_specular [INFERRED 0.85]
- **Poly Haven Asphalt Texture Variants** — polyhaven_asphalt_02_diffuse, polyhaven_asphalt_02_roughness, polyhaven_asphalt_02_ao, polyhaven_asphalt_02_displacement, polyhaven_asphalt_pit_lane_diffuse, polyhaven_asphalt_pit_lane_roughness, polyhaven_asphalt_pit_lane_ao, polyhaven_asphalt_pit_lane_displacement, polyhaven_asphalt_track_diffuse, polyhaven_asphalt_track_roughness, polyhaven_asphalt_track_ao, polyhaven_asphalt_track_displacement [INFERRED 0.85]
- **Teapot Asset Textures** — texture_bricks2, texture_bricks2_specular [INFERRED 0.85]

## Communities (54 total, 18 thin omitted)

### Community 0 - "Standard Library Includes"
Cohesion: 0.06
Nodes (40): attrib_t, callback_t, callback_t_, exportFaceGroupToShape(), fixIndex(), index_t, InitMaterial(), LoadMtl() (+32 more)

### Community 1 - "SIMD/Intrinsics Headers"
Cohesion: 0.07
Nodes (44): stbi__clamp(), stbi_convert_iphone_png_to_rgb(), stbi_convert_wchar_to_utf8(), stbi__do_zlib(), stbi_failure_reason(), stbi__fopen(), stbi_hdr_to_ldr_gamma(), stbi_hdr_to_ldr_scale() (+36 more)

### Community 2 - "Mesh Rendering System"
Cohesion: 0.05
Nodes (30): Buffers, EBO, VAO, VBO, getWhiteTexture(), Material, ambient, diffuse (+22 more)

### Community 3 - "Extra Asset Generator"
Cohesion: 0.10
Nodes (33): add_box(), add_cylinder(), add_pyramid(), bbox_from_verts(), build_billboards(), build_containers(), build_crowd(), build_tower() (+25 more)

### Community 4 - "F1 Scene Generator"
Cohesion: 0.11
Nodes (44): add_box(), add_cylinder(), add_lights(), bbox_gl(), box_uv(), build_barriers(), build_car_body(), build_grandstand() (+36 more)

### Community 5 - "nlohmann JSON Core"
Cohesion: 0.09
Nodes (30): back(), boolean(), empty(), end_array(), end_object(), get_number_float(), get_string(), is_discarded() (+22 more)

### Community 6 - "nlohmann JSON Types"
Cohesion: 0.08
Nodes (23): at(), compares_unordered(), contains(), convert(), emplace_back(), erase(), erase_internal(), front() (+15 more)

### Community 7 - "stb_image JPEG Processing"
Cohesion: 0.08
Nodes (38): load_jpeg_image(), resample_row_1(), stbi__blinn_8x8(), stbi__compute_y(), stbi__compute_y_16(), stbi__convert_16_to_8(), stbi__convert_8_to_16(), stbi__convert_format16() (+30 more)

### Community 8 - "nlohmann JSON Iterators"
Cohesion: 0.12
Nodes (22): begin(), cbegin(), cend(), count(), crbegin(), crend(), dump_float(), emplace() (+14 more)

### Community 10 - "stb_image BMP/Format Parsing"
Cohesion: 0.15
Nodes (32): stbi__bmp_info(), stbi__bmp_parse_header(), stbi__bmp_test(), stbi__bmp_test_raw(), stbi__check_png_header(), stbi__get16le(), stbi__get32le(), stbi__gif_info() (+24 more)

### Community 11 - "Blender Asset Converter"
Cohesion: 0.09
Nodes (13): apply_transforms(), clear_scene(), create_clean_material(), decimate_if_dense(), export_obj_clean(), extract_textures_from_original(), import_asset(), parse_args() (+5 more)

### Community 12 - "stb_image Huffman/Compression"
Cohesion: 0.19
Nodes (26): stbi__bit_reverse(), stbi__bitreverse16(), stbi__build_fast_ac(), stbi__compute_huffman_codes(), stbi__err(), stbi__extend_receive(), stbi__fill_bits(), stbi__grow_buffer_unsafe() (+18 more)

### Community 13 - "Camera System"
Cohesion: 0.10
Nodes (14): Camera, Camera::Camera(), cameraFrontDirection, cameraPosition, cameraRightDirection, cameraTarget, cameraUpDirection, pitch (+6 more)

### Community 14 - "Main Application Entry"
Cohesion: 0.13
Nodes (21): cameraBlocked(), chaseDesired(), cleanup(), cubeFaceDirection(), glCheckError_(), initOpenGLState(), initOpenGLWindow(), initRain() (+13 more)

### Community 15 - "stb_image PNG/JPEG Loading"
Cohesion: 0.18
Nodes (25): stbi__addsizes_valid(), stbi__bitcount(), stbi__bmp_load(), stbi__convert_format(), stbi__do_png(), stbi__getn(), stbi__gif_load(), stbi__hdr_load() (+17 more)

### Community 16 - "stb_image Huffman/Build"
Cohesion: 0.16
Nodes (25): stbi__at_eof(), stbi__build_huffman(), stbi__cleanup_jpeg(), stbi__copyval(), stbi__cpuid3(), stbi__decode_jpeg_header(), stbi__decode_jpeg_image(), stbi__free_jpeg_components() (+17 more)

### Community 17 - "nlohmann JSON Basic Types"
Cohesion: 0.15
Nodes (18): accept(), array(), basic_json(), diff(), flatten(), from_bjdata(), from_bson(), from_cbor() (+10 more)

### Community 18 - "nlohmann JSON Binary"
Cohesion: 0.13
Nodes (14): binary(), binary_t, get_binary(), get_impl(), get_impl_ptr(), get_ptr(), is_binary(), is_boolean() (+6 more)

### Community 19 - "nlohmann JSON Exception Handling"
Cohesion: 0.10
Nodes (6): get_token_string(), hex_bytes(), json_sax_acceptor, number_integer(), operator "" _json_pointer(), parse_error()

### Community 20 - "Car State & Physics"
Cohesion: 0.12
Nodes (20): carBlocked(), CarState, accentColor, accentMix, bodyTransform, cruiseSpeed, distance, laneOffset (+12 more)

### Community 21 - "Poly Haven Asset Pipeline"
Cohesion: 0.12
Nodes (16): Poly Haven OpenGL Asset Pipeline Skill, Poly Haven Asphalt 02 Ambient Occlusion, Poly Haven Asphalt 02 Diffuse, Poly Haven Asphalt 02 Displacement, Poly Haven Asphalt 02 Roughness, Poly Haven Asphalt Pit Lane Ambient Occlusion, Poly Haven Asphalt Pit Lane Diffuse, Poly Haven Asphalt Pit Lane Displacement (+8 more)

### Community 22 - "Window System"
Cohesion: 0.21
Nodes (6): Window, dimensions, window, WindowDimensions, height, width

### Community 24 - "stb_image Transparency/PNG"
Cohesion: 0.27
Nodes (10): stbi__compute_transparency(), stbi__compute_transparency16(), stbi__create_png_image(), stbi__create_png_image_raw(), stbi__de_iphone(), stbi__expand_png_palette(), stbi__get32be(), stbi__get_chunk_header() (+2 more)

### Community 25 - "nlohmann JSON Value Types"
Cohesion: 0.17
Nodes (12): type(), value_t, array, binary, boolean, discarded, null, number_float (+4 more)

### Community 26 - "Track/Spline System"
Cohesion: 0.23
Nodes (11): Aabb, max, min, buildPath(), catmullRom(), catmullRomTangent(), laneForward(), lanePoint() (+3 more)

### Community 27 - "Asset Initialization"
Cohesion: 0.21
Nodes (9): addAsset(), initCars(), initModels(), loadModel(), loadSceneCoords(), SceneAsset, model, name (+1 more)

### Community 28 - "nlohmann JSON Encoding"
Cohesion: 0.31
Nodes (7): decode(), split(), to_bjdata(), to_bson(), to_cbor(), to_msgpack(), to_ubjson()

### Community 29 - "OpenCode/Blender MCP Config"
Cohesion: 0.18
Nodes (10): args, command, env, mcp, blender, polyhaven, args, command (+2 more)

### Community 30 - "Scene Coordinates"
Cohesion: 0.20
Nodes (7): SceneCoords, carForward, carStart, lightHeads, waypoints, wheelAxle, wheelCenters

### Community 31 - "Input/Drive Mode Handlers"
Cohesion: 0.31
Nodes (8): enterDriveMode(), exitDriveMode(), keyboardCallback(), mouseCallback(), nearestSplineDistance(), resetFocusedCar(), snapChaseCamera(), windowResizeCallback()

### Community 32 - "nlohmann JSON Number Parsing"
Cohesion: 0.25
Nodes (6): dump_integer(), get_number_unsigned(), is_negative_number(), number_unsigned(), number_unsigned_t, remove_sign()

### Community 33 - "nlohmann JSON Namespace"
Cohesion: 0.32
Nodes (6): is_structured(), namespace(), NLOHMANN_BASIC_JSON_TPL_DECLARATION(), NLOHMANN_JSON_NAMESPACE_BEGIN(), std::string to_string(), string_t_helper()

### Community 34 - "nlohmann JSON Scanning"
Cohesion: 0.33
Nodes (5): add(), get(), scan(), skip_bom(), skip_whitespace()

### Community 35 - "Render Pipeline"
Cohesion: 0.33
Nodes (6): renderRain(), renderScene(), renderShadowPass(), renderSkybox(), setLightUniforms(), updateRain()

### Community 36 - "stb_image GIF Support"
Cohesion: 0.60
Nodes (5): stbi__gif_header(), stbi__gif_load_next(), stbi__gif_parse_colortable(), stbi__out_gif_code(), stbi__process_gif_raster()

### Community 37 - "Car Setup Configuration"
Cohesion: 0.40
Nodes (5): CarSetup, accentColor, gridOffset, laneOffset, speed

## Knowledge Gaps
- **119 isolated node(s):** `MOVE_FORWARD`, `MOVE_BACKWARD`, `MOVE_RIGHT`, `MOVE_LEFT`, `cameraPosition` (+114 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 269 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **18 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `json_sax_dom_callback_parser` connect `nlohmann JSON Core` to `nlohmann JSON Number Parsing`, `C Standard Library Includes`, `nlohmann JSON Binary`, `nlohmann JSON Exception Handling`, `nlohmann JSON Encoding`?**
  _High betweenness centrality (0.038) - this node is a cross-community bridge._
- **What connects `MOVE_FORWARD`, `MOVE_BACKWARD`, `MOVE_RIGHT` to the rest of the system?**
  _119 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `Standard Library Includes` be split into smaller, more focused modules?**
  _Cohesion score 0.05827505827505827 - nodes in this community are weakly interconnected._
- **Why does `CarState` connect `Car State & Physics` to `Track/Spline System`, `Asset Initialization`, `Main Application Entry`, `Scene Coordinates`?**
  _High betweenness centrality (0.030) - this node is a cross-community bridge._
- **Should `SIMD/Intrinsics Headers` be split into smaller, more focused modules?**
  _Cohesion score 0.07431693989071038 - nodes in this community are weakly interconnected._
- **Why does `operator<()` connect `nlohmann JSON Types` to `nlohmann JSON Core`, `nlohmann JSON Iterators`, `C Standard Library Includes`, `nlohmann JSON Basic Types`, `nlohmann JSON Value Types`?**
  _High betweenness centrality (0.021) - this node is a cross-community bridge._
- **Should `Mesh Rendering System` be split into smaller, more focused modules?**
  _Cohesion score 0.05026300409117475 - nodes in this community are weakly interconnected._