# F1 Night Circuit — Simulator 3D OpenGL

Simulator 3D interactiv de Formula 1 pe timp de noapte, dezvoltat în **C++17** și **OpenGL Core Profile (4.1 / 4.3)**, cu circuit generat pe spline-uri Catmull-Rom, adversari AI competitivi, sistem de Pit Stop cu mecanici animați și pipeline modern de iluminare și post-procesare în timp real.

## Funcționalități principale

- **Scenă F1 completă (`models/f1_circuit/`)**:
  - Circuit asfaltat închis (`970.4 m` lungime, `14 m` lățime) cu vibratoare, bariere de protecție și platou pentru linia boxelor.
  - **4 monoposturi F1 detaliate** (aripă față cu *endplates*, nas conic, *Halo*, cască pilot, *sidepods*, *airbox* cu *T-Cam*, *shark fin*, difuzor spate, eleron DRS și lumină de ploaie/ERS pulsatorie) cu **3 livery-uri distincte** și roți independente (`wheel_fl/fr/rl/rr`).
  - Tribună principală cu spectatori animați (`crowd.obj`), clădirea boxelor, turn de control, `6` stâlpi de nocturnă, `45` panouri publicitare cu branduri reale (inclusiv **UTCN** și **LIDL**) și `204` pini randați prin GPU instancing.
- **Moduri de simulare și cameră**:
  - **Free Cam**, **Chase Camera** (`V`), **Drive Mode** (`C`) cu fizică de accelerație/frânare/drift la `120 Hz` și **Presentation Tour** (`P`).
  - **Adversari AI**: viteză competitivă (`88–94%` din viteza maximă a jucătorului), anticiparea virajelor prin *lookahead* multi-punct, aspirație (*slipstream*), depășiri pe culoare libere și slider live **AI Pace** (`0.75x–1.30x`).
  - **Sistem Pit Stop**: oprirea în Pit Box-ul din fața boxelor (`< 7.5 m/s` sau `E`/`G`) activează ridicarea pe cricuri, animația celor 4 mecanici, montarea unui set nou de pneuri și resetarea uzurii. Pe uscat, **Soft** oferă cel mai bun ritm, **Medium** echilibrează ritmul și durata de viață, iar **Hard** rezistă cel mai mult. **Inter** oferă cea mai bună aderență între 10% și 60% umezeală, iar **Wet** peste 60%.
- **Grafică și efecte în timp real**:
  - Iluminare **Blinn-Phong** cu **Forward+ tiled lighting** (127 lumini punctiforme), lumină direcțională (lună/soare) cu **Shadow Mapping PCF 3×3**, și far spot.
  - Pipeline **HDR** cu **Bloom** (ping-pong Gaussian blur), tone mapping **ACES Filmic**, **SSR** pe asfalt umed, **TAA**, **Volumetric Light Shafts**, **Motion Blur**, **Parallax Mapping**, ciclu zi–noapte, ploaie cu vânt și spray de la roți.
  - **GPU Frustum Culling** prin compute shader (`shaders/cull.comp`) + `glDrawElementsInstancedIndirect`.
  - Interfață de control în timp real cu **Dear ImGui** (`H`).

## Dependențe (Linux)

- Compilator `g++` cu suport C++17
- `OpenGL` (`libGL`)
- `GLFW 3` (`libglfw3-dev`)
- `GLEW` (`libglew-dev`)
- `GLM` (`libglm-dev`)
- Bibliotecile incluse în repo: `Dear ImGui` (`third_party/imgui/`), `tiny_obj_loader.h`, `stb_image.h`, `json.hpp`

## Compilare și rulare

```bash
# Compilare
make

# Compilare și lansare
make run

# Curățare fișiere build
make clean
```

*(Opțional, regenerarea asset-urilor 3D și a texturilor: `python3 generate_f1_scene.py && python3 generate_extra_assets.py && python3 generate_pine_instances.py`.)*

## Controale rapide

| Tastă / Control | Acțiune |
|---|---|
| `W` `A` `S` `D` + `Mouse` | Mișcare și orientare în Free Cam (`Shift` = viteză 3x) |
| `C` | Intră / ieși din **Drive Mode** (`W`/`S` accelerație/frână/marșarier, `A`/`D` direcție, `Shift` frână de mână) |
| `V` / `P` | Comută **Chase Camera** / **Presentation Tour** |
| `B` / `R` | Schimbă monopostul focalizat / resetează mașina pe pistă |
| `E` / `G` | Declanșează **Pit Stop** în zona boxelor / trimite mașina direct în Pit Box |
| `Space` | Pauză / reluare mașini |
| `H` / `Tab` | Afișează / ascunde panoul ImGui / capturează-eliberează cursorul |
| `1` `2` `3` `4` | Mod randare: `Solid`, `Wireframe`, `Point`, `Flat/Smooth shading` |
| `K` / `L` | Comută reflectoarele (`Floodlights`) / farul spot al mașinii |
| `F` / `-` / `=` | Comută ceața / ajustează densitatea ceții |
| `O` / `[` / `]` | Comută Bloom / ajustează expunerea (`Exposure`) |
| `T` | Schimbă ora cerului (noapte, răsărit, zi, apus) |
| `Z` / `X` | Scalează monopostul focalizat (`0.5x – 2.0x`) |
| `Esc` | Închide aplicația |

Pentru detalii tehnice complete (arhitectură, algoritmi, structuri de date și model grafic), consultați [DOCUMENTATIE_SPG.md](DOCUMENTATIE_SPG.md).
