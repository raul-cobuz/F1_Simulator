# Documentația Proiectului — Simulator 3D Formula 1 Multi-Circuit (OpenGL)

---

## 1. Cuprins

- [1. Cuprins](#1-cuprins)
- [2. Prezentarea temei](#2-prezentarea-temei)
- [3. Scenariul](#3-scenariul)
  - [3.1. Descrierea scenei și a obiectelor](#31-descrierea-scenei-și-a-obiectelor)
  - [3.2. Funcționalități](#32-funcționalități)
- [4. Detalii de implementare](#4-detalii-de-implementare)
  - [4.1. Funcții și algoritmi](#41-funcții-și-algoritmi)
    - [4.1.1. Soluții posibile](#411-soluții-posibile)
    - [4.1.2. Motivarea abordării alese](#412-motivarea-abordării-alese)
  - [4.2. Modelul grafic](#42-modelul-grafic)
  - [4.3. Structuri de date](#43-structuri-de-date)
  - [4.4. Ierarhia de clase și module](#44-ierarhia-de-clase-și-module)
- [5. Prezentarea interfeței grafice utilizator / manual de utilizare](#5-prezentarea-interfeței-grafice-utilizator--manual-de-utilizare)
- [6. Concluzii și dezvoltări ulterioare](#6-concluzii-și-dezvoltări-ulterioare)
- [7. Referințe](#7-referințe)

---

## 2. Prezentarea temei

Proiectul reprezintă o aplicație grafică interactivă 3D dezvoltată în **C++17** și **OpenGL 4.1 Core Profile** [1] ce simulează un campionat de **Formula 1 (sezonul 2026)** pe trei circuite reale: **Autodromo Nazionale Monza**, **Silverstone Circuit** și **Circuit de Monaco**. Scena integrează trasee închise cu geometrie curbată continuă (generate prin spline-uri Catmull-Rom [11] din coordonate geografice reale), infrastructură completă de cursă (clădirea boxelor cu 10 garaje individuale, zonă de *Pit Box* cu mecanici animați, tribună cu spectatori, portal de start/sosire cu 5 lumini roșii, turn de control, panouri publicitare, vegetație și tunel iluminat la Monaco) și o grilă completă de **20 de monoposturi / 10 echipe**, care concurează autonom sau sub controlul direct al utilizatorului (`Drive Mode`).

Din punct de vedere tehnic, aplicația demonstrează un pipeline modern de randare în timp real, construit peste arhitectura de laborator SPG [10]: iluminare **Blinn-Phong** [10, 12] cu surse multiple gestionată prin **Forward+ tiled point lighting** (până la `137` lumini punctiforme în Texture Buffer Objects, `GL_TEXTURE_BUFFER`), **Shadow Mapping** dinamic cu filtrare PCF 3×3 [10], randare **HDR** cu **Bloom** (ping-pong Gaussian blur) și tone mapping **ACES Filmic** [14], **Screen-Space Reflections (SSR)** pe asfaltul umed, **Temporal Anti-Aliasing (TAA)** cu *velocity buffer* per-obiect, raze volumetrice (*light shafts*), *motion blur*, *parallax mapping*, selecție de frustum pe CPU și instanțiere GPU (`glDrawElementsInstanced`) pentru pădurea de pini, **Instant Replay** (buffer circular de `12 s` cu camere TV automate), interfață completă în **Dear ImGui** [5], sinteză audio în timp real prin **miniaudio** [15] și o arhitectură modulară cross-platform (**Windows**, **macOS**, **Linux**) compilată cu **CMake** și verificată prin **CTest**.

![Meniul principal al simulatorului F1 2026](docs/screenshots/menu_principal.png)

---

## 3. Scenariul

### 3.1. Descrierea scenei și a obiectelor

Aplicația suportă încărcarea dinamică a trei circuite definite în `tracks/circuits.json` și generate procedural prin `generate_f1_scene.py`, `generate_extra_assets.py`, `generate_circuit.py` și `generate_monaco.py`:

| Circuit | Eveniment | Lungime reală | Tururi (Full) | Elemente specifice |
|---|---|---|---|---|
| **Autodromo Nazionale Monza** | `ITALIAN GRAND PRIX` | `5.793 km` | `53` | Șicanele Rettifilo, Roggia și Ascari, Lesmo 1 & 2, Curva Alboreto, pădure de pini instanțiată, panouri 150/100/50 m |
| **Silverstone Circuit** | `BRITISH GRAND PRIX` | `5.891 km` | `52` | Maggotts–Becketts–Chapel, Hangar Straight (zonă DRS dedicată), Copse, Stowe |
| **Circuit de Monaco** | `MONACO GRAND PRIX` | `3.337 km` | `78` | Traseu stradal cu elevație, zonă de port (`riviera`), clădiri urbane, palmieri și **tunel iluminat** (`tunnel_lights`) |

Principalele elemente 3D ale scenei (pentru lățimea asfaltului `14.0 m`, `trackHalfWidth = 7.0 m`) sunt:

1. **Pista, vibratoarele și barierele (`track.obj`, `curbs.obj`, `barriers.obj`)**:
   - Pista include traseul principal închis (reconstruit prin spline Catmull-Rom din perechi longitudine/latitudine) și platoul asfaltat al liniei boxelor (`X ∈ [-61, 61]`).
   - Vibratoarele (`1.5 m` lățime) mărginesc interiorul și exteriorul virajelor, fiind întrerupte pe porțiunea de intrare/ieșire spre linia boxelor.
   - Barierele de protecție încadrează întregul circuit, lăsând deschidere controlată în dreptul boxelor și generând cutii `Aabb` pentru detecția coliziunilor.
2. **Arcul de start/finish și semaforul (`start_bridge.obj`)**:
   - Traversează pista principală la `X = 0` (`Z ∈ [26.8, 59.2]`), cu stâlpii de susținere separați geometric în afara asfaltului și semafor de start cu 5 lumini roșii pentru procedura de *Lights Out*.
3. **Tribuna și spectatorii (`grandstand.obj`, `crowd.obj`, `cornerCrowds`)**:
   - Tribuna principală cu 6 trepte este amplasată paralel cu linia dreaptă de start/sosire, completată de tribune în viraje.
   - Mulțimea (`crowd.obj`) este formată din spectatori low/mid-poly articulați, aliniați pe rânduri cu culoare de acces și textura atlas `crowd.png` (`512x512`, 8 variante cromatice de echipamente).
4. **Clădirea boxelor, cele 10 stații Pit Box și mecanicii (`pit_building.obj`, `pit_box.obj`, `pit_mechanic.obj`, `containers.obj`)**:
   - Clădirea boxelor dispune de **10 garaje frontale numerotate** (câte unul pentru fiecare echipă din grila F1 2026: Ferrari, McLaren, Red Bull, Mercedes, Aston Martin, Williams, Alpine, Racing Bulls, Haas, Audi), dublate de containere de transport.
   - Fiecare stație (`pitStations[0..9]`) are marcaje 3D pe asfalt, o consolă suspendată cu semafor LED dinamic (`currentPitSignalColor`) și **4 mecanici animați** (`pit_mechanic.obj`) echipați cu cască, combinezon și pistol pneumatic.
5. **Panourile publicitare (`billboards.obj`)**:
   - Dispunere perimetrală față-verso cu fundații de beton, stâlpi metalici și 3 proiectoare superioare; atlasul `billboards.png` (`1024x1024`) afișează branduri reale și instituții (inclusiv **UTCN**, **LIDL**, **PIRELLI**, **BREMBO**, **SHELL**, **RED BULL**, **MONSTER ENERGY**, **MICHELIN**).
6. **Turnul de control, stâlpii de nocturnă și vegetația (`tower.obj`, `light_poles.obj`, `trees.obj`, `pine_tree.obj`)**:
   - Turnul de control (`34 m` înălțime), `6` stâlpi de nocturnă (`18.3 m` înălțime) cu reflectoare punctiforme, vegetație perimetrală și pini instanțiați (`pine_tree.obj`, `pine_instances.json`).
7. **Grila completă de 20 de monoposturi F1 2026 și Safety Car (`carBodies`, `carFrontWings`, `carHelmets`, `carDrsFlaps`, `carWheels`, `paceCarAsset`)**:
   - Fiecare dintre cele 20 de monoposturi are șasiu detaliat, aripă față detașabilă la impact (`carFrontWings`), cască de pilot (`carHelmets`), clapetă DRS animată (`carDrsFlaps`), sistem Halo, difuzor spate, lumină spate pulsatorie (ploaie/ERS) și 4 roți independente (`wheel_fl/fr/rl/rr.obj`) cu inel lateral colorat dinamic în funcție de compoziția pneului (**Soft / Medium / Hard / Inter / Wet**).
   - În condiții de neutralizare a cursei, pe circuit intră fizic un **Safety Car** (`paceCarAsset`).

![Circuitul Monaco — Tunelul iluminat cu reflexii SSR pe asfalt](docs/screenshots/monaco_zi.png)

### 3.2. Funcționalități

- **Meniu complet de cursă și calificări**:
  - Selecție circuit (**Monza**, **Silverstone**, **Monaco**), selecție pilot din grila F1 2026 (`20` piloți / `10` echipe), distanță de cursă (`5`, `10`, `20` tururi sau distanță completă), compoziție de start, cameră inițială, cutie de viteze (`Automatic` / `Manual`), ambreiaj la start (`Auto` / `Manual Left Ctrl`), asistență Pit Stop (`Assisted` / `Manual`), realism avarii (`None` / `Low` / `Medium` / `Ultra-Realistic`), limite de pistă (`Off` / `Softened 3x` / `Ultra-Realistic`) și vreme (`Dry Clear` / `Dynamic Weather`).
  - **3 formate de grilă**: *Basic Grid Order (P1–P20)*, *One-Shot Qualifying* (1 tur lansat pe pistă liberă cu ceilalți 19 piloți randați ca *ghost cars* translucide fără coliziune) și *Knockout Qualifying (Q1 / Q2 / Q3)* (3 etape eliminatorii a câte 1 tur lansat, ca în Formula 1).
  - **Car Setup / Garage**: reglaj aripă față/spate (`1–50`), distribuție frână (`50–66%`), presiune pneuri față/spate, rigiditate suspensie, blocaj diferențial (`50–100%`) și 3 preseturi (`Balanced`, `MonzaLowDrag`, `HighDownforce`), cu estimare live a vitezei maxime.
- **Patru moduri de cameră + navigare liberă**:
  - *Free Cam*: deplasare `WASD` + mouse cu coliziune AABB față de obstacole.
  - *Chase Camera*, *Cockpit Camera* (vedere din cască cu Halo și oglindire laterală pe `←`/`→`), *T-Cam* (ciclare prin `V`) și *Presentation Tour* (`P`, tur orbital automat).
- **Fizică avansată în `Drive Mode` (`C`, la `120 Hz`)**:
  - **Powertrain în 8 trepte** (`3800–12200 RPM`), masă variabilă cu combustibilul (`798 kg` uscat + până la `110 kg` combustibil), **DRS** (`Q`) cu deschidere animată a eleronului și reducere cu `20%` a rezistenței aerodinamice, **ERS** (`Left Alt` boost `+6.5 m/s²`, regenerare la frânare).
  - **Model termic și uzură pneuri**: temperaturi separate de suprafață și miez (`surfaceTemp`, `coreTemp`), *graining*, *blistering*, murdărire (*dirt*) la ieșirea în decor, uzură și pană (`carcassDamage`).
  - **Avarii la coliziuni**: impactul frontal poate rupe aripa față (necesitând `+4 s` suplimentare la Pit Stop), avariile de podea reduc forța de apăsare și cresc rezistența la înaintare, iar loviturile la roți pot provoca pană.
  - **Asisturi de pilotaj**: `ABS`, `Traction Control` (`Off` / `Medium` / `Full`) și `Dynamic Racing Line` colorată dinamic în funcție de viteză și aderență (verde = accelerație, galben = ridicare picior, roșu = frânare).
- **Inteligență Artificială și Strategie de Cursă**:
  - Adversarii AI folosesc *lookahead* multi-punct pe spline, *slipstream*, depășiri pe culoare libere, manevre defensive, erori ocazionale pe ud/uzură și strategie activă de boxe (*undercut*, *overcut*, tranziție la *Inter*/*Wet* în funcție de prognoza meteo).
- **Sistem interactiv de Pit Stop & Sugestii de Strategie**:
  - Oprirea în garajul propriu (sau `E`/`G` în Free Practice) declanșează ridicarea pe cricuri, animația celor 4 mecanici, eventuale reparații de aripă față și schimbul de pneuri. Echipa trimite carduri interactive de strategie (`Accept [Y]` / `Refuse [6]`) când detectează ferestre de *undercut*, ploaie sau avarii.
- **Race Control complet (`VSC`, `Safety Car`, `Red Flag`, `Blue Flags`, Penalizări)**:
  - Incidentele persistente declanșează steag galben pe sector, **Virtual Safety Car** (referință `24 m/s`), **Safety Car** fizic pe pistă sau **Steag Roșu** (suspendare și restart de pe grilă cu 5 lumini). Steagurile albastre avertizează piloții întârziați la `80 m`. Depășirea sub steag galben, viteza peste `80 km/h` pe Pit Lane (`M` limitator), *Jump Start*, intrarea pe boxe închise sau 3 depășiri ale limitelor pistei adaugă `+5 s` penalizare.
- **Weather Director & Ciclu Zi–Noapte**:
  - Vreme dinamică (`Clear`, `Drizzle`, `Heavy`, `Drying`) cu prognoză pe următoarele 3 minute (6 ferestre a câte 30 s), ploaie cu vânt (`2000` picături), spray de la roți, umezire/uscare progresivă a asfaltului și 4 momente ale zilei prin `T`.
- **Audio 3D (`miniaudio`) & Team Radio**:
  - Sinteză în timp real pentru motor, patinaj/derapaj, ploaie, pistol pneumatic, tonuri de start și tonuri radio, plus mesaje **Team Radio** (istoric 8 transmisii, raport rapid pe `I`, voce opțională prin `espeak-ng` / `spd-say`).
- **Instant Replay (`F4`, `Replay.hpp` / `Replay.cpp`)**:
  - Buffer circular de `12 s` (`361` eșantioane la `1/30 s`), camere TV automate pe marginea pistei (inclusiv în tunelul din Monaco delimitat prin `tv_tunnel`), redare `1x`/`0.5x`, pauză (`Space`), căutare `±2 s` (`←`/`→`) sau din slider și restaurare integrală a sesiunii la ieșire (`Esc`/`F4`).

![Startul cursei pe grilă — 5 lumini roșii și bară RPM optimă](docs/screenshots/grand_prix_grid.png)

---

## 4. Detalii de implementare

### 4.1. Funcții și algoritmi

#### 4.1.1. Soluții posibile

1. **Randare HDR cu Bloom și Tone Mapping**:
   - *Alternativa A (LDR standard)*: randare directă în framebuffer-ul implicit (`GL_RGBA8`) cu tăiere (*clamp*) a valorilor peste `1.0`; sursele luminoase puternice (semafoare, stopuri ERS, faruri) își pierd dinamica.
   - *Alternativa B (HDR + MRT + Blur Gaussian + ACES Filmic)*: randare în `GL_RGBA16F` cu separarea pragului de luminozitate (`MRT`), blur separabil ping-pong și compunere cu curbă ACES Filmic [14].
2. **Shadow Mapping dinamic**:
   - *Alternativa A (Umbre statice)*: incompatibilă cu cele 20 de monoposturi în mișcare și cu ciclul zi–noapte.
   - *Alternativa B (Shadow Mapping dinamic `2048×2048` cu PCF 3×3)*: oferă umbre dinamice pentru toate elementele scenei cu cost controlat pe GPU.
3. **Optimizarea geometriei repetitive (vegetație și spectatori)**:
   - *Alternativa A (Apeluri individuale `Draw()` per obiect)*: generează un număr foarte mare de *draw calls* și bottleneck pe driver.
   - *Alternativa B (Mesh unificat cu Atlas UV pentru spectatori + GPU Instancing cu selecție de frustum pentru pini)*: combinarea spectatorilor în `crowd.obj` și desenarea pinilor cu `glDrawElementsInstanced` menține numărul de apeluri de randare minim.
4. **Detecția coliziunilor și limitele pistei**:
   - *Alternativa A (Coliziune exactă triunghi-cu-triunghi)*: cost prohibitiv pentru 20 de monoposturi la `120 Hz`.
   - *Alternativa B (Cutii AABB + puncte de eșantionare pe axa mașinii + distanță laterală față de spline)*: permite rezolvarea rapidă a coliziunilor cu barierele, detecția contactului fiecărei roți cu asfaltul/vibratorul/decorul (`sampleTireContacts`) și evaluarea precisă a depășirii limitelor pistei.
5. **Simularea dinamicii vehiculului și a pneurilor**:
   - *Alternativa A (Viteză scalară simplă fără trepte sau temperaturi)*: comportament arcade lipsit de strategie.
   - *Alternativa B (Model powertrain în 8 trepte + masă variabilă + model termic/uzură per roată)*: permite gestionarea realistă a lansării de pe grilă, patinajului, temperaturii pneurilor și ferestrelor de Pit Stop.
6. **Arhitectura codului și distribuția multi-platformă**:
   - *Alternativa A (Fișier monolitic + Makefile local Linux)*: dificil de întreținut, testat unitar și portat pe Windows/macOS.
   - *Alternativa B (Modularizare pe domenii + CMake + CTest)*: separă clar fizica, randarea, cursa, audio, UI și controlul cursei, permițând compilarea nativă pe Windows, macOS și Linux și rularea testelor automate fără fereastră grafică.

#### 4.1.2. Motivarea abordării alese

1. **HDR + Ping-Pong Gaussian Blur + ACES Filmic**: În `Rendering.cpp`, scena este randată în `hdrFBO` (`GL_RGBA16F`) cu atașamente multiple (`hdrColorTex`, `hdrBrightTex`, `hdrVelocityTex`), urmată de 2 iterații de blur separabil (`shaders/blur.frag`) și tone mapping **ACES Filmic** (`shaders/postprocess.frag`) [14]. Astfel, sursele emisive (semaforul de start, stopul spate `6.2 * strobe`, LED-urile boxelor) produc un halou curat fără a satura detaliile nocturne.
2. **Shadow Mapping `2048×2048` cu PCF 3×3**: În `initShadowResources()` și `renderShadowPass()`, harta de adâncime `GL_DEPTH_COMPONENT24` este proiectată ortografic pe volumul scenei. Folosirea `glCullFace(GL_FRONT)` și `glPolygonOffset(2.0f, 4.0f)` pentru obiectele solide (și dezactivarea culling-ului pentru elementele subțiri precum `billboards`, `trees`, `crowd`) elimină *shadow acne*, iar eșantionarea PCF 3×3 netezește marginile umbrelor.
3. **Instanțiere GPU pentru pini și Atlas UV pentru spectatori**: Pinii din `pine_instances.json` sunt filtrați după frustum și desenați printr-un singur apel `glDrawElementsInstanced` din `Mesh.cpp`, în timp ce spectatorii din `crowd.obj` folosesc un mesh unificat cu atlas `512x512` (8 echipamente) și animație colectivă în `Rendering.cpp`.
4. **Coliziuni AABB segmentate și puncte multiple pe șasiu**: În `CarPhysics.cpp`, `resolveStaticCollisions()` testează 3 puncte de eșantionare pe axa longitudinală a monopostului împotriva cutiilor `Aabb` ale barierelor și ignoră cutiile suspendate (`box.min.y > 1.8f`, precum grinda superioară a portalului de start), păstrând pista liberă și permițând *wall sliding* realist. Impacturile cu viteză mare declanșează sistemul de avarii (`frontWing`, podea, pană la roată).
5. **Powertrain în 8 trepte, model termic al pneurilor și fizică la `120 Hz`**: Simularea rulează cu pas fix `FIXED_DT = 1/120 s` și interpolare a stării (`CarSnapshot` -> `interpolateCarRenderState`) pentru randare fluidă. Cutia în 8 trepte (`GEAR_REDLINE_SPEED`) și masa dinamică (`798 kg` + combustibil) modelează accelerația și patinajul, în timp ce `updateTires()` calculează temperatura suprafeței/miezului, uzura și pierderea de aderență pe ud sau la supraîncălzire.
6. **Modularizare + CMake + CTest**: Codul a fost împărțit în 19 module `.cpp`/`.hpp` legate în biblioteca statică `game_core` din `CMakeLists.txt`. Aceasta permite testarea automată a fizicii, a regulilor de cursă, a strategiei AI și a sesiunilor complete pe toate cele 3 circuite prin cele 9 suite **CTest**.

![Cursa pe linia dreaptă la Monza — Live Timing Leaderboard și Telemetrie](docs/screenshots/cursa_monza_straight.png)

---

### 4.2. Modelul grafic

Pipeline-ul complet de randare executat în `renderScene()` (`Rendering.cpp`) respectă următoarea succesiune de pași:

1. **Pregătirea proiecției (TAA Jitter & Cer)**:
   - Dacă `taaEnabled` este activ, matricea `projection` primește un decalaj sub-pixel din secvența Halton în 8 pași.
   - `updateSky()` actualizează direcția soarelui/lunii și `dayFactor`; `updateLightSpaceMatrix()` recalculează proiecția ortografică a umbrei.
2. **Pasul de adâncime — Shadow Pass (`renderShadowPass()`)**:
   - Se leagă `shadowFBO` (`2048×2048`), se folosesc shaderele `shaders/depth.vert` + `shaders/depth.frag`, și se randează geometria statică, elementele specifice circuitului, stațiile de boxe, mecanicii, pinii instanțiați, Safety Car-ul și cele 20 de monoposturi (cu aripile față, căștile și clapetele DRS).
3. **Forward+ Light Clustering & Selecție Instanțe**:
   - `updateLighting()` populează 4 **Texture Buffer Objects** (`GL_TEXTURE_BUFFER` pe unitățile `9..12`, formate `GL_RGBA32F` / `GL_R32I`) pentru o grilă de `16 × 10` tile-uri pe ecran (maxim `32` lumini/tile) cu până la `137` surse (`6` reflectoare de nocturnă, `120` lumini de pistă, `10` semafoare Pit Box și `1` beacon de start).
   - Pinii vizibili în frustum sunt selectați pe CPU (`cullPines()`, extragere plane Gribb–Hartmann) și încărcați în `pineVisibleVBO` pentru randare cu `glDrawElementsInstanced`.
4. **Pasul principal de geometrie în HDR (`hdrFBO`)**:
   - Se randează toate obiectele folosind `shaders/scene.vert` și `shaders/scene.frag` în țintele `hdrColorTex` (`GL_RGBA16F`), `hdrBrightTex` (`GL_RGBA16F`) și `hdrVelocityTex` (`GL_RG16F`) cu `hdrDepthTex` (`GL_DEPTH_COMPONENT24`).
   - **Transformări spațiale**: Fiecare obiect aplică $M_{\text{clip}} = P \cdot V \cdot M$, cu $N = (\text{mat3})(M^{-1})^T$. Pentru roțile monoposturilor (`updateCarTransforms()`), fiecare roată centrată la origine suferă transformarea compusă:
     $$M_{\text{roată}} = M_{\text{car}} \cdot S_{\text{scale}} \cdot T(\text{wheelCenter}_i) \cdot R_y(\text{steerAngle}) \cdot R_{\text{axle}}(\text{wheelSpin})$$
     unde bracajul $R_y$ se aplică roților față (`i < 2`).
   - **Iluminare Blinn-Phong cu surse multiple**: `scene.frag` combină componenta ambientală, lumina direcțională globală (umbră PCF 3×3), până la `32` lumini punctiforme din tile-ul curent, farul spot al mașinii focalizate și contribuția emisivă HDR (`emissiveColor`). Pentru suprafețele `track`, `curbs`, `barriers` și `pit_building` se aplică opțional *parallax mapping*.
   - **Ghost Cars, Dynamic Racing Line & Efecte atmosferice**: În calificări, adversarii sunt randați cu transparență (`objectAlpha < 1.0`). În `Drive Mode`, `racingLineShader` (`shaders/racing_line.vert/.frag`) desenează trasa optimă colorată dinamic. `renderSkybox()` desenează cerul procedural (`shaders/skybox.frag`), iar ploaia (`RAIN_COUNT = 2000` segmente) și particulele de spray (`particles.vert/.frag`) cresc progresiv `trackWetness`.
   - **Cele 4 moduri de vizualizare**: `Solid` (`GL_FILL`, tasta `1`), `Wireframe` (`GL_LINE`, tasta `2`), `Point` (`GL_POINT`, tasta `3`) și `Flat / Smooth shading` (`4`, prin `cross(dFdx(fPosition), dFdy(fPosition))`).
5. **Post-procesare (`postProcess()`)**:
   - **SSR (`shaders/ssr.frag`)**: reflexii *screen-space* pe asfaltul umed, modulate de `trackWetness`.
   - **TAA (`shaders/taa.frag`)**: acumulare temporală cu reproiecție pe baza `hdrVelocityTex` și *neighborhood clamping* 3×3.
   - **Volumetric Light Shafts (`shaders/volumetric.frag`)**: raymarching prin harta de umbre la jumătate de rezoluție.
   - **Bloom (`shaders/blur.frag`)**: 2 iterații de blur Gaussian separabil ping-pong pe `hdrBrightTex`.
   - **Compunere finală (`shaders/postprocess.frag`)**: combină scena, *motion blur* direcțional pe 8 eșantioane, *light shafts*, *bloom*, tone mapping **ACES Filmic** și corecție gamma `1/2.2`.
6. **Interfața Dear ImGui**: desenată peste imaginea finală cu `GL_FILL` (meniu start, HUD broadcast, Live Timing, Track Map & telemetrie, Powertrain Dash, Team Radio, panoul `Race Control`).

![Vedere Cockpit pe ploaie la Monaco — Halo, pneuri Inter, reflexii SSR](docs/screenshots/monaco_cockpit_ploaie.png)

![Mod de randare Wireframe (GL_LINE) pe circuitul Monaco](docs/screenshots/wireframe_mode.png)

---

### 4.3. Structuri de date

Principalele structuri de date sunt definite în `GameTypes.hpp`, `Mesh.hpp`, `RaceControl.hpp`, `WeatherDirector.hpp` și `TeamRadio.hpp`:

| Structură | Fișier | Câmpuri principale și rol |
|---|---|---|
| `gps::Vertex` | `Mesh.hpp` | `Position`, `Normal`, `TexCoords` — datele per-vertex transmise în `VBO`. |
| `gps::Texture` / `gps::Material` | `Mesh.hpp` | `id`, `type`, `path`, respectiv coeficienții `ambient`, `diffuse`, `specular`. |
| `gps::Buffers` | `Mesh.hpp` | Identificatorii OpenGL `VAO`, `VBO`, `EBO`, `instanceVBO`. |
| `Aabb` / `PointLight` | `GameTypes.hpp` | Cutii de coliziune pentru bariere/obiecte și lumini punctiforme pentru Forward+. |
| `SceneCoords` | `GameTypes.hpp` | Coordonatele scenei (`carStart`, `drsDetection/Start/End`, `lightHeads[6]`, `wheelCenters[4]`, `waypoints`). |
| `TireCompoundInfo` | `GameTypes.hpp` | Cele 5 compoziții (`Soft`, `Medium`, `Hard`, `Inter`, `Wet`), curba de aderență pe ud (`grip[5]`), `serviceDistance` și `TireThermalProfile`. |
| `TireState` / `TireWork` | `GameTypes.hpp` | Stare per roată (`surfaceTemp`, `coreTemp`, `wear`, `carcassDamage`, `graining`, `blistering`, `dirt`, `contact`). |
| `GarageSetup` | `GameTypes.hpp` | Setări de garaj (`frontWing`, `rearWing`, `brakeBias`, `frontTyrePsi`, `rearTyrePsi`, `suspensionStiffness`, `differentialLock`). |
| `CarSnapshot` | `GameTypes.hpp` | Stare salvată pentru interpolarea fizicii la `120 Hz` (`position`, `yaw`, `roll`, `pitch`, `steerAngle`, `wheelSpin`, `drsAngle`, `progress`). |
| `CarTiming` / `SectorTiming` | `GameTypes.hpp` | Cronometraj pe 3 sectoare, cel mai bun tur, `lapTrace` / `bestTrace` (`1024` pași) pentru *live delta*. |
| `RaceRules` | `GameTypes.hpp` | Stare DRS (`drsQualified`, `drsAvailable`, `drsActive`), baterie ERS (`battery`), `fuelKg`, treaptă (`gear`), `rpm`, penalizări. |
| `CarState` | `GameTypes.hpp` | Starea completă a fiecăruia dintre cele 20 de monoposturi (fizică, AI, `tires[4]`, `timing`, `rules`, `pitStop`, `setup`, `damage`). |
| `RaceControl` | `RaceControl.hpp` | `ControlFlag` (`Green`, `VSC`, `SafetyCar`, `Returning`, `Red`), `vscDelta`, `infringements`, `blue` flags. |
| `WeatherDirector` | `WeatherDirector.hpp` | Faze meteo (`Clear`, `Drizzle`, `Heavy`, `Drying`), `rain`, `wetness` și metoda `forecast()` (6 ferestre × 30 s). |
| `TeamRadio` | `TeamRadio.hpp` | Coadă de mesaje cu cooldown per `RadioTopic`, istoric 8 mesaje și proces opțional de sinteză vocală. |

**Buffere OpenGL principale**:
- `shadowFBO` + `shadowMap` (`GL_DEPTH_COMPONENT24`, `2048×2048`).
- `hdrFBO` (`hdrColorTex`, `hdrBrightTex` `GL_RGBA16F`, `hdrVelocityTex` `GL_RG16F`, `hdrDepthTex` `GL_DEPTH_COMPONENT24`), `ssrFBO`, `taaFBO[2]`, `volFBO`, `blurFBO[2]`, `quadVAO/quadVBO`.
- Forward+ Texture Buffer Objects (`GL_TEXTURE_BUFFER`, unitățile `9..12`): `lightPositions`, `lightColors`, `tileCounts`, `tileIndices`.
- `rainVAO/VBO`, `rainParticleVAO/VBO`, `skyboxVAO/VBO`.

---

### 4.4. Ierarhia de clase și module

Aplicația utilizează o arhitectură modulară în C++17, organizată în biblioteca `game_core` (`CMakeLists.txt`), orchestrată de `main.cpp`:

```text
main.cpp (Buclă principală cu pas fix 120 Hz, inițializare, dispatch sesiuni)
 ├── App.hpp/cpp          — Configurare fereastră, input tastatură/mouse, camere (Free/Chase/Cockpit/T-Cam/Tour)
 ├── Session.hpp/cpp      — Meniu principal, Calificări (One-Shot & Q1/Q2/Q3), Start cu 5 lumini, clasament final
 ├── Track.hpp/cpp        — Încărcare circuite din JSON, spline Catmull-Rom, detecție suprafață și zonă DRS
 ├── CarPhysics.hpp/cpp   — Fizică 120 Hz, powertrain 8 trepte, pneuri/termic, avarii coliziuni, setup garaj
 ├── Race.hpp/cpp         — AI racecraft (lookahead, slipstream, depășiri), reguli DRS/ERS, timing pe sectoare
 ├── PitStop.hpp/cpp      — Stații de boxe, animație 4 mecanici, strategie AI (undercut/overcut) & sugestii player
 ├── RaceControl.hpp/cpp  — Steaguri galbene, VSC, Safety Car fizic, Red Flag, Blue Flags, penalizări +5s
 ├── Replay.hpp/cpp       — Instant Replay (buffer 12 s, camere TV fixe, tunnel check, slow-motion)
 ├── WeatherDirector.hpp  — Evoluție dinamică a ploii, umezire/uscare asfalt și prognoză pe 3 minute
 ├── RaceAudio.hpp/cpp    — Sinteză audio în timp real prin miniaudio (motor, pneuri, ploaie, pistol, start, radio)
 ├── TeamRadio.hpp/cpp    — Sistem de transmisii radio cu priorități, istoric și TTS opțional pe Linux
 ├── Assets.hpp/cpp       — Încărcare dinamică a modelelor 3D, a livery-urilor și a activelor per circuit
 ├── Rendering.hpp/cpp    — Shadow Pass, Forward+, HDR, Skybox, Ploaie, Racing Line, SSR, TAA, Light Shafts, Bloom, ACES
 ├── UI.hpp/cpp           — Interfața Dear ImGui (Meniu, Garage, Live Timing, Track Map, Powertrain Dash, Race Control)
 └── Clase de bază (spațiul de nume gps):
      ├── gps::Window     (Window.h / Window.cpp)   — Context OpenGL 4.1 Core, GLFW, GLEW, HiDPI, sRGB, MSAA 4x
      ├── gps::Camera     (Camera.hpp / Camera.cpp) — Cameră 3D (view matrix lookAt, yaw/pitch, deplasare)
      ├── gps::Shader     (Shader.hpp / Shader.cpp) — Încărcare, compilare și linkare shadere GLSL
      └── gps::Model3D    (Model3D.hpp / Model3D.cpp)
           ├── tiny_obj_loader                    — Parsare fișiere .obj/.mtl
           ├── stb_image                          — Încărcare texturi .png (sRGB vs. liniar)
           └── gps::Mesh  (Mesh.hpp / Mesh.cpp)   — Gestionare VAO/VBO/EBO/instanceVBO și Draw / DrawInstanced
```

![Pit Stop activ la Box 1 Ferrari — mecanici animați și semafor LED](docs/screenshots/pit_stop_monza.png)

---

## 5. Prezentarea interfeței grafice utilizator / manual de utilizare

### Compilare, rulare și testare

Proiectul suportă atât compilarea cu **CMake** (recomandată pentru Windows, macOS și Linux, incluzând suita de teste **CTest**), cât și `Makefile`-ul clasic pe Linux:

```bash
# Compilare cu CMake (binar: build-cmake/opengl_app) + rulare teste
cmake -S . -B build-cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-cmake -j
ctest --test-dir build-cmake --output-on-failure

# Alternativ pe Linux cu Makefile (binar: ./opengl_app)
make && make run
```

De asemenea, există arhive pre-compilate cross-platform pentru predare: `Simulator-Windows-x64.zip`, `Simulator-macOS-Universal.zip` și `Simulator-Linux-x86_64.tar.gz`.

### Elemente ale interfeței grafice (Dear ImGui)

1. **Meniul principal (`##GrandPrixMenu`)**: alegerea circuitului (Monza, Silverstone, Monaco), a pilotului din grila 2026, distanța cursei, pneurile, camera, cutia de viteze, ambreiajul, asistența la boxe, realismul avariilor și al limitelor de pistă, vremea, acces la **Car Setup / Garage**, **Free Practice** și **START GRAND PRIX** (cu selecția formatului de grilă/calificări).
2. **HUD-ul de cursă (`Broadcast HUD`, `Live Timing / Leaderboard` pe `J`, `Track Map & Telemetrie`, `Powertrain Dash`, `Team Radio`)**: afișează poziția, turul curent, timpii pe sectoare, uzura și temperatura pneurilor, graficul viteză/accelerație/frână pe ultimele `30 s`, treapta de viteză, RPM, combustibilul rămas, bateria ERS și mesajele radio.
3. **Panoul de control live (`Race Control`, activat/ascuns cu `H`)**: FPS, timp de cadru, **Weather Director / Forecast**, **Pit strategy**, **Audio**, **Team Radio**, **Driving assists** (`ABS`, `Traction Control`, `Dynamic Racing Line`), **Tire telemetry** (temperaturi suprafață/miez, avarii aripă/podea/pneu), **Race controls** (declanșare VSC / Safety Car / Red Flag pentru demonstrație), **Render Mode** (`Solid` / `Wireframe` / `Point` / `Flat shading`), **Lighting & Atmosphere** și **Post FX** (`SSR`, `TAA`, `Motion blur`, `Light shafts`, `Parallax`).

![Panoul de control Dear ImGui (Race Control, Weather Director, Tire Telemetry, Post FX)](docs/screenshots/imgui_control_panel.png)

![Drive Mode în Chase Camera — Prompt de strategie Pit Crew și Track Map](docs/screenshots/drive_chase_hud.png)

### Tabel complet de taste și controale

| Tastă / Control | Mod activ | Acțiune |
|---|---|---|
| `W` / `A` / `S` / `D` + `Mouse` | Free Cam | Deplasare și orientare cameră (`Shift` = viteză `3x`) |
| `W` / `S` | Drive Mode / Grilă | Accelerație / frână (`S` `0.2 s` la oprire cuplează marșarierul); pe grilă dozează turația optimă |
| `A` / `D` | Drive Mode | Bracaj roți față stânga / dreapta |
| `Left` / `Right Shift` | Drive Mode | Frână de mână (supravirare controlată / drift) |
| `Left Ctrl` | Grilă (Manual Clutch) | Menține ambreiajul apăsat și eliberează la stingerea celor 5 lumini roșii |
| `Up` / `Down` | Drive Mode (Manual) | Schimbă treapta de viteză în sus / jos |
| `C` | Oricare | Intră / ieși din **Drive Mode** pe monopostul focalizat |
| `V` | Oricare | Parcurge camerele **Chase → Cockpit → T-Cam → Free** |
| `←` / `→` | Cockpit / T-Cam | Privire laterală stânga / dreapta |
| `P` | Oricare | Pornește / oprește turul orbital de prezentare (`Presentation Tour`) |
| `B` / `R` | Non-Drive / Oricare | Schimbă monopostul focalizat / resetează mașina pe cel mai apropiat punct al pistei |
| `Q` / `Left Alt` | Drive Mode | Activează/dezactivează **DRS** / ține apăsat pentru **ERS Boost** |
| `M` | Drive Mode | Activează / dezactivează limitatorul de `80 km/h` pe Pit Lane |
| `U` / `Y` | Oricare | Ciclează următorul compus de pneuri / confirmă sau anulează **Box This Lap** (sau acceptă sugestia echipei) |
| `E` / `G` | Free Practice | Declanșează Pit Stop în zona boxelor / trimite mașina direct în Pit Box |
| `J` / `I` / `N` | Oricare | Afișează/ascunde **Live Timing** / cere raport **Team Radio** / oprește-pornește sunetul |
| `F4` / `Space` / `F2` / `Esc` | Oricare | **Instant Replay** / pauză-reluare / revine la meniul de start / închide aplicația |
| `H` / `Tab` | Oricare | Afișează / ascunde panoul `Race Control` / capturează-eliberează cursorul |
| `1` / `2` / `3` / `4` | Oricare | Mod randare: `Solid` / `Wireframe` / `Point` / `Flat-Smooth shading` |
| `K` / `L` | Oricare | Comută reflectoarele (`Floodlights`) / farul spot al mașinii |
| `F` / `-` / `=` | Oricare | Comută ceața / scade / crește densitatea ceții |
| `O` / `[` / `]` | Oricare | Comută Bloom / scade / crește expunerea (`Exposure`) |
| `T` / `Z` / `X` | Oricare | Ciclează ora cerului (`0.5h`, `6.2h`, `12.0h`, `18.3h`) / scalează monopostul focalizat |

---

## 6. Concluzii și dezvoltări ulterioare

Proiectul demonstrează integrarea coerentă a unui simulator 3D complet de Formula 1 în OpenGL modern, îmbinând generarea procedurală de circuite reale (**Monza**, **Silverstone**, **Monaco**) cu o grilă completă de **20 de monoposturi**, camere multiple (**Free**, **Chase**, **Cockpit**, **T-Cam**, **Tour**), fizică la `120 Hz` (powertrain în 8 trepte, DRS/ERS, model termic al pneurilor, avarii la coliziuni), sistem interactiv de **Pit Stop** cu mecanici animați, **Race Control** complet (VSC, Safety Car, Red Flag, Blue Flags, penalizări), **Weather Director** dinamic, sinteză audio **miniaudio** cu **Team Radio** și un pipeline grafic complet în timp real (Forward+ tiled lighting, PCF shadows, HDR + Bloom + ACES, SSR, TAA, Light Shafts, Motion Blur, Parallax Mapping).

Arhitectura modulară în `game_core` și suita de **10 teste automate CTest** (inclusiv `replay_tests`) asigură stabilitatea logicii de cursă, a reluărilor, a fizicii și a strategiei AI, iar compilarea cu **CMake** oferă executabile native pe Windows, macOS și Linux.

**Direcții viitoare de dezvoltare**:
- **Multiplayer în rețea locală (LAN / UDP)** pentru dueluri directe între doi piloți pe aceeași pistă.
- **Vedere Cockpit cu volan animat și ecran LED integrat** pe volanul 3D (treaptă, turație, delta).
- **Export telemetrie CSV/JSON** pentru analiza post-cursă a tururilor și a temperaturilor de pneuri.

---

## 7. Referințe

1. Khronos Group, *OpenGL 4.1 / 4.3 Core Profile Specification & OpenGL Shading Language (GLSL)*, https://www.khronos.org/opengl/
2. *GLFW: Multi-platform library for OpenGL, OpenGL ES, Vulkan, window and input*, https://www.glfw.org/
3. *GLEW: The OpenGL Extension Wrangler Library*, https://glew.sourceforge.net/
4. *GLM: OpenGL Mathematics*, https://github.com/g-truc/glm
5. Omar Cornut, *Dear ImGui: Bloat-free Graphical User Interface for C++*, https://github.com/ocornut/imgui
6. Syoyo Fujita, *tinyobjloader: Tiny but powerful single file wavefront obj loader*, https://github.com/tinyobjloader/tinyobjloader
7. Sean Barrett, *stb_image.h: Single-file public domain image loader*, https://github.com/nothings/stb
8. *Blender Foundation — Blender 4.2 LTS & Python API (`bpy`)*, https://www.blender.org/
9. *Poly Haven — Public Domain 3D Assets & PBR Textures*, https://polyhaven.com/
10. Universitatea Tehnică din Cluj-Napoca (UTCN), *Sisteme de Prelucrare Grafică (SPG) — Suport de curs și lucrări de laborator (OpenGL, Modelare 3D, Iluminare Blinn-Phong, Shadow Mapping, Post-procesare)*.
11. Edwin Catmull, Raphael Rom, *A Class of Local Interpolating Splines*, Computer Aided Geometric Design, 1974 (interpolare Catmull-Rom pentru traseul circuitelor).
12. James F. Blinn, *Models of Light Reflection for Computer Synthesized Pictures*, ACM SIGGRAPH Computer Graphics, 1977 (modelul de reflexie Blinn-Phong).
13. Gil Gribb, Klaus Hartmann, *Fast Extraction of Viewing Frustum Planes from the World-View-Projection Matrix*, 2001.
14. Krzysztof Narkowicz, *ACES Filmic Tone Mapping Curve*, 2016 (curba de tone mapping din `shaders/postprocess.frag`).
15. David Reid, *miniaudio — Single file audio playback and capture library (v0.11.23)*, https://miniaud.io/
16. *f1-circuits — Formula 1 circuit GeoJSON coordinates*, `tracks/LICENSE.txt`.
