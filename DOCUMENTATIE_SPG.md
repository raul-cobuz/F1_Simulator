# Documentația Proiectului — Simulator 3D F1 Night Circuit (OpenGL)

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
  - [4.4. Ierarhia de clase](#44-ierarhia-de-clase)
- [5. Prezentarea interfeței grafice utilizator / manual de utilizare](#5-prezentarea-interfeței-grafice-utilizator--manual-de-utilizare)
- [6. Concluzii și dezvoltări ulterioare](#6-concluzii-și-dezvoltări-ulterioare)
- [7. Referințe](#7-referințe)

---

## 2. Prezentarea temei

Proiectul reprezintă o aplicație grafică interactivă 3D dezvoltată în **C++17** și **OpenGL Core Profile (4.1 / 4.3)** [1] ce simulează un **circuit de Formula 1 pe timp de noapte** (*F1 Night Circuit*). Scena integrează un circuit închis cu geometrie curbată continuă (generată prin spline-uri Catmull-Rom [11]), infrastructură completă de cursă (clădirea boxelor, zonă de *Pit Box*, tribună cu spectatori, portal de start/sosire, turn de control, panouri publicitare, vegetație) și patru monoposturi de Formula 1 care concurează autonom sau sub controlul direct al utilizatorului (`Drive Mode`).

Din punct de vedere tehnic, aplicația urmărește demonstrarea unui pipeline modern de randare în timp real, construit peste arhitectura de laborator SPG [10]: iluminare **Blinn-Phong** [10, 12] cu surse multiple gestionată prin **Forward+ tiled point lighting** (127 de lumini punctiforme în SSBO), **Shadow Mapping** dinamic cu filtrare PCF [10], randare **HDR** cu **Bloom** (ping-pong Gaussian blur) și tone mapping **ACES Filmic** [14], **Screen-Space Reflections (SSR)** pe asfaltul udat de ploaie, **Temporal Anti-Aliasing (TAA)**, raze volumetrice (*light shafts*), *GPU-driven frustum culling* cu compute shader [1] și **instancing indirect** pentru pădurea de pini, respectiv interfață de control în timp real cu **Dear ImGui** [5].

---

## 3. Scenariul

### 3.1. Descrierea scenei și a obiectelor

Scena se desfășoară pe un teren plan extins (`ground.obj`, `[-1000, 1000]`) în jurul unui circuit cu lungimea de **`970.444 m`** și lățimea asfaltului de **`14.0 m`** (`TRACK_HALF = 7.0 m`), definit prin `22` puncte de control în OpenGL (`waypoints_gl` din `models/f1_circuit/scene_coords.json`). Principalele elemente 3D ale scenei sunt:

1. **Pista, vibratoarele și barierele (`track.obj`, `curbs.obj`, `barriers.obj`)**:
   - Pista (`484` vertecși, `484` fețe) include atât traseul principal închis, cât și platoul asfaltat al liniei boxelor (`X ∈ [-61, 61]`, `Z ∈ [47, 59.5]`).
   - Vibratoarele (`curbs.obj`, `1.5 m` lățime) mărginesc interiorul și exteriorul pistei, fiind întrerupte curat pe porțiunea de intrare/ieșire spre linia boxelor.
   - Barierele din beton (`barriers.obj`, înălțime `1.4 m`, situate la `10.0 m` de axul pistei) încadrează întregul circuit, lăsând o deschidere controlată în dreptul boxelor și închizând platoul la capete (`X = ±60.5`).
2. **Arcul de start/finish (`start_bridge.obj`)**:
   - Situat la `X = 0`, traversează atât pista principală, cât și linia boxelor (`Z ∈ [26.8, 59.2]`), cu semafoare suspendate la `Y = 8.35 m` și doi stâlpi de susținere amplasați strict în afara asfaltului.
3. **Tribuna și spectatorii (`grandstand.obj`, `crowd.obj`)**:
   - Tribuna principală (`X ∈ [-80, 80]`, `Z ∈ [7.5, 25.5]`, `6` trepte cu înălțimi între `0.9 m` și `5.4 m`) este amplasată paralel cu linia dreaptă de start/sosire.
   - Mulțimea (`crowd.obj`, `72.664` vertecși, `108.996` triunghiuri) este formată din spectatori low/mid-poly articulați (picioare în postură așezată sau în picioare, trunchi conic cu umeri, brațe în repaus sau ridicate în urale, gât, cap și șapcă), aliniați ordonat pe câte două rânduri pe fiecare treaptă, cu culoare de acces libere la fiecare `25 m` și orientați spre pistă. Textura atlas `crowd.png` (`512x512`) oferă 8 variante cromatice de echipamente ale echipelor.
4. **Clădirea boxelor, zona Pit Box și mecanicii (`pit_building.obj`, `pit_box.obj`, `pit_mechanic.obj`, `containers.obj`)**:
   - Clădirea boxelor (`X ∈ [-73, 73]`, `Z ∈ [59, 77]`) dispune de 10 garaje frontale și este dublată în spate de containere de transport și anexe tehnice (`containers.obj`).
   - În fața garajelor centrale (`center = (18.0, 0.0, 53.5)`) se află zona de **Pit Box** (`pit_box.obj`, `488` vertecși): marcaje pe asfalt (chenar roșu/galben, linie de ghidare, chevroane, 4 ținte pentru roți), o consolă suspendată cu semafor LED dinamic și două borne luminoase.
   - Cei **4 mecanici low-poly** (`pit_mechanic.obj`, `72` vertecși per mecanic, echipați cu cască, combinezon și pistol pneumatic de roți) așteaptă la marginea boxei și se animă spre cele 4 roți în timpul opririi.
5. **Panourile publicitare (`billboards.obj`)**:
   - `45` de panouri publicitare față-verso (`6.840` vertecși) dispuse în exteriorul barierelor și orientate perpendicular spre pistă. Fiecare panou are fundații din beton, doi stâlpi metalici cu contravântuiri spate, ramă metalică și bară superioară cu 3 proiectoare.
   - Atlasul `billboards.png` (`1024x1024`) afișează 8 branduri reale și instituții: **LIDL**, **UTCN** (*Universitatea Tehnică din Cluj-Napoca*), **PIRELLI**, **BREMBO**, **SHELL**, **RED BULL**, **MONSTER ENERGY** și **MICHELIN**, cu panourile **UTCN** și **LIDL** poziționate vizibil imediat pe linia dreaptă de start/sosire.
6. **Turnul de control, stâlpii de nocturnă și vegetația (`tower.obj`, `light_poles.obj`, `trees.obj`, `pine_tree.obj`)**:
   - Turnul de control (`tower.obj`, înălțime `34 m`) este amplasat în zona interioară a circuitului (`X = 0, Z = -30`).
   - Cei `6` stâlpi de nocturnă (`light_poles.obj`, înălțime `18.3 m`) susțin reflectoarele principale ale pistei.
   - Vegetația este formată din copaci/tufișuri perimetrale (`trees.obj`) și `204` pini instanțiați GPU (`pine_tree.obj`, `pine_instances.json`), poziționați strict în afara pistei, tribunei, boxelor și panourilor publicitare.
7. **Monoposturile F1 și roțile (`car_body.obj`, `car_body_2.obj`, `car_body_3.obj`, `wheel_fl/fr/rl/rr.obj`)**:
   - Cele 4 monoposturi utilizează modele low/mid-poly detaliate (`600` vertecși, `900` triunghiuri per șasiu) cu aripă față multi-element și *endplates*, nas conic sculptat, podea de carbon cu *bargeboards* și difuzor spate cu 4 strake-uri, *sidepods* cu *undercut*, *cockpit*, cască pilot cu vizieră, sistem **Halo**, *airbox* cu *T-Cam*, *shark fin*, brațe de suspensie, eleron spate cu clapetă DRS și **lumină roșie spate (Rain/ERS light)** cu pulsație stroboscopică.
   - Cele 3 livery-uri dedicate (`car_body.png`, `car_body_2.png`, `car_body_3.png`, `512x512`) sunt completate de roți separate centrate la origine (`130` vertecși, `192` triunghiuri) cu jantă multi-spiță și inel lateral colorat dinamic în funcție de compoziția pneurilor (**Soft / Medium / Hard / Inter**).

### 3.2. Funcționalități

- **Patru moduri de cameră**:
  - *Free Cam*: navigare liberă `WASD` + orientare din mouse, cu coliziune AABB față de obstacole și limitele scenei (`SCENE_MIN`, `SCENE_MAX`).
  - *Chase Camera* (`V`): urmărire lină (*exponential smoothing*) în spatele monopostului focalizat (`focusedCar`).
  - *Drive Mode* (`C`): preluarea controlului manual al monopostului focalizat (`WASD` accelerație/frână/marșarier/direcție, `Shift` frână de mână/derapaj, suspensie cu *roll* și *pitch*, coliziuni elastice cu barierele și celelalte monoposturi).
  - *Presentation Tour* (`P`): tur orbital automat în jurul circuitului la înălțime variabilă.
- **Adversari AI competitivi**: mașinile autonome rulează la ~88–94% din viteza maximă a jucătorului pe liniile drepte, anticipează virajele printr-un *lookahead* multi-punct pe spline, beneficiază de aspirație (*slipstream*) și execută depășiri pe culoare libere sau manevre defensive inclusiv față de jucător.
- **Sistem interactiv de Pit Stop**: oprirea la viteză mică în Pit Box (sau activarea prin `E` / `G` / buton ImGui) declanșează secvența de `2.8 s` cu ridicare pe cricuri, animație a celor 4 mecanici, schimbarea vizuală a pneurilor și un boost temporar de viteză și accelerație timp de `25 s`.
- **Ciclu zi–noapte și efecte atmosferice**: timp al cerului ajustabil (`skyTime` continuu sau 4 preseturi prin `T`), nori procedurali, stele și lună în `skybox.frag`, ploaie cu vânt (`2000` picături), particule de stropi și spray de la roțile din spate (`MAX_RAIN_PARTICLES = 1200`), umezire progresivă a asfaltului (`trackWetness`), ceață exponențială la pătrat și lumina roșie spate pulsatorie pe ploaie/în boxe.
- **Moduri de randare și post-procesare configurabile live**: Solid / Wireframe / Point, Flat / Smooth shading, activare/dezactivare lumini (lună/soare, 6 reflectoare, 120 lumini de pistă, far spot), SSR, TAA, Motion Blur, Light Shafts, Bloom, Parallax Mapping și ajustare *Exposure*.

---

## 4. Detalii de implementare

### 4.1. Funcții și algoritmi

#### 4.1.1. Soluții posibile

1. **Randare HDR cu Bloom și Tone Mapping**:
   - *Alternativa A (LDR standard)*: randare directă în framebuffer-ul implicit (`GL_RGBA8`) cu tăiere (*clamp*) a valorilor peste `1.0`. Simplu, dar farurile, semnalizările LED ale boxelor și lumina de ploaie își pierd intensitatea și nu pot genera halou realist.
   - *Alternativa B (HDR cu Single-Pass Bloom sau Downsample Mip Chain)*: randare în țintă `GL_RGBA16F` cu două atașamente (`MRT`: culoare + prag de luminozitate), urmată fie de filtrare multi-nivel pe piramidă de mipmap-uri, fie de filtru Gaussian separabil (ping-pong) și tone mapping ACES Filmic [14].
2. **Shadow Mapping dinamic**:
   - *Alternativa A (Umbre statice / Lightmaps precalculat)*: cost redus la rulare, dar incompatibil cu monoposturile aflate în mișcare continuă și cu schimbarea unghiului luminii în ciclul zi-noapte.
   - *Alternativa B (Shadow Mapping dinamic cu hartă de adâncime și filtrare PCF [10] sau Cascaded Shadow Maps)*: o hartă ortografică de adâncime (`2048x2048`) actualizată la fiecare cadru cu `glCullFace(GL_FRONT)` și filtrare PCF 3×3 oferă umbre dinamice pentru toate obiectele și mașinile la un cost controlat.
3. **Optimizarea geometriei repetitive (vegetație și spectatori)**:
   - *Alternativa A (Apeluri individuale `Draw()` per obiect)*: ~204 draw calls pentru pini și mii pentru spectatori, generând bottleneck sever pe CPU/driver OpenGL.
   - *Alternativa B (Batching static într-un singur mesh vs. GPU Instancing + Compute Culling)*: combinarea geometriei într-un singur `.obj` cu atlas UV elimină draw call-urile multiple pentru obiecte cu animație comună (`crowd.obj`), în timp ce pentru instanțe identice dispersate pe un perimetru larg (`pine_tree.obj`), `glDrawElementsInstancedIndirect` combinat cu *frustum culling* în compute shader (`cull.comp`) [1] reduce atât draw call-urile, cât și numărul de triunghiuri trimise spre rasterizare.
4. **Detecția coliziunilor**:
   - *Alternativa A (Coliziune exactă triunghi-cu-triunghi)*: precizie maximă, dar cost computațional prohibitiv pentru 484+ segmente de barieră și zeci de panouri la `120 Hz`.
   - *Alternativa B (Bounding boxes AABB + sfere de coliziune multiple pe axa mașinii)*: aproximarea șasiului prin 3 cercuri/sfere (`offset ∈ {-1.3, 0.0, 1.3}`) testate împotriva cutiilor AABB ale barierelor/obstacolelor și împotriva celorlalte mașini asigură rezolvare rapidă și alunecare lină (*wall sliding*) cu restituție.
5. **Inteligența artificială a monoposturilor**:
   - *Alternativa A (Viteză constantă pe spline)*: simplu, dar nerealist (mașinile nu frânează în acele de păr și nu interacționează între ele sau cu jucătorul).
   - *Alternativa B (Lookahead cinematic pe curbură + automat de stare pentru depășire/apărare + slipstream)*: eșantionarea curburii în mai multe puncte înaintea mașinii și calculul benzilor libere permite un ritm competitiv, dueluri roată-la-roată și reacție naturală față de mașina manuală a jucătorului.
6. **Sistemul de Pit Stop**:
   - *Alternativa A (Reset instantaneu al pneurilor printr-o tastă)*: lipsit de imersiune vizuală și fără integrare în spațiul 3D al circuitului.
   - *Alternativa B (Zonă dedicată pe platoul boxelor cu mașină de stare temporizată și mecanică animată)*: integrare fizică (deschiderea barierei, marcaje 3D, semafor LED) și temporizare realistă cu schimb vizual de pneuri.
7. **Pipeline-ul de generare a modelelor 3D**:
   - *Alternativa A (Import brut de modele externe multi-material cu texturi arbitrare)*: risc de erori de încărcare, căi absolute în `.mtl`, texturi NPOT sau formate sRGB aplicate greșit pe hărți de reflexie.
   - *Alternativa B (Generare/conversie standardizată prin scripturi Python/Blender [8, 9])*: garantează 1 material per `.obj`, căi relative curate în `.mtl`, dimensiuni putere a lui 2 pentru `.png` și separare explicită sRGB vs. liniar în `Model3D`.

#### 4.1.2. Motivarea abordării alese

1. **HDR + Ping-Pong Gaussian Blur + ACES Filmic**: S-a ales randarea în `GL_RGBA16F` cu două atașamente (`fColor` și `fBrightColor` cu prag `smoothstep(0.8, 1.6, brightness)` în `shaders/scene.frag`), urmată de 2 iterații de blur separabil orizontal/vertical (`shaders/blur.frag`) și compunere finală cu tone mapping **ACES Filmic** și corecție gamma `1/2.2` (`shaders/postprocess.frag`) [14]. Astfel, sursele emisive puternice (stopul de ploaie `6.2 * strobe`, LED-urile boxelor, discul lunii/soarelui) produc un efect de *Bloom* curat, fără a satura detaliile întunecate ale scenei nocturne.
2. **Shadow Mapping dinamic 2048×2048 cu PCF 3×3**: În `initShadowResources()` și `renderShadowPass()`, harta de adâncime `GL_DEPTH_COMPONENT24` este proiectată ortografic pe volumul circuitului (`[-230, 240] × [0, 40] × [-150, 90]`). Folosirea `glCullFace(GL_FRONT)` și `glPolygonOffset(2.0f, 4.0f)` pentru obiectele solide (și dezactivarea culling-ului pentru obiectele subțiri: `billboards`, `trees`, `crowd`) elimină fenomenul de *shadow acne*, iar eșantionarea PCF 3×3 din `shadowFactor()` netezește marginile umbrelor.
3. **GPU Instancing + Compute Frustum Culling pentru pini și Mesh unificat cu Atlas UV pentru Crowd**: Pentru cele `204` instanțe ale modelului `pine_tree.obj`, compute shader-ul `shaders/cull.comp` testează sferele limită împotriva celor 6 plane ale frustumului (metoda Gribb–Hartmann [13]) și populează atomic buffer-ul `pineVisibleVBO` și argumentele `DrawArgs`, desenând toate instanțele vizibile într-un singur `glDrawElementsInstancedIndirect`. Pentru spectatorii din `crowd.obj`, s-a optat pentru un mesh unificat mapat pe un atlas `512x512` (8 echipamente distincte) cu animație colectivă de entuziasm în `renderScene()`, menținând un singur draw call și o amprentă optimă în VRAM/RAM.
4. **Coliziuni AABB segmentate + separarea stâlpilor arcului de start**: Inițial, arcul de start (`start_bridge`) avea o singură cutie AABB care acoperea și spațiul liber de deasupra asfaltului, blocând trecerea în `Drive Mode` (deoarece `resolveStaticCollisions` testa doar în planul `XZ`). Soluția aleasă a separat `start_bridge` în grinda superioară (`Y ∈ [8.0, 10.0]`) și `start_bridge_pillars` (`Z ∈ [26.8, 28.2]` și `[57.8, 59.2]`), iar `resolveStaticCollisions()` ignoră cutiile cu `box.min.y > 1.8f`, păstrând coliziunea 3D pentru `cameraBlocked()` și lăsând întreaga lățime a pistei complet liberă. Mașinile folosesc 3 puncte de eșantionare (`offset ∈ {-1.3, 0.0, 1.3}`) pentru rezolvare precisă a coliziunilor cu barierele și între ele.
5. **AI competitiv cu Lookahead cinematic, Slipstream și Depășiri**: Vitezele de bază din `CAR_SETUPS` (`48.2–51.8 m/s`, ~88–94% din `DRIVE_MAX_SPEED = 55.0 m/s`) și slider-ul `aiPace` (`0.75x–1.30x`) sunt modulate de curbura eșantionată la 5 distanțe (`0, 8, 16, 26, 38 m`) prin formula cinematică $v_{\text{permis}} = \sqrt{v_{\text{viraj}}^2 + 2 \cdot a_{\text{frânare}} \cdot d}$. Când un AI urmărește o mașină la `2.2–34.0 m`, primește un boost de *slipstream* de până la `+5.2 m/s`; dacă un culoar lateral (`±3.3 m`) este liber, schimbă trasa rapid fără a frâna inutil și respectă spațiul lateral (`2.45 m`) în duelurile roată-la-roată cu jucătorul.
6. **Sistemul de Pit Stop în platoul boxelor**: Bariera exterioară a fost deschisă în zona `X ∈ [-58, 58]` cu asfalt dedicat (`Z ∈ [47, 59.5]`). Oprirea în Pit Box (`X ∈ [10.5, 25.5], Z ∈ [50.0, 57.0]`) la viteză `< 7.5 m/s` (sau prin `E`/`G`) activează `updateCarPitStop()` pe durata `2.8 s`: mașina este ridicată pe cricuri (`+8.5 cm`), cei 4 mecanici avansează din așteptare spre roți cu vibrație de pistol pneumatic (`computePitMechanicTransforms()`), la `62%` se schimbă compoziția pneurilor (`TIRE_COMPOUNDS`) cu recolorarea inelului lateral al roților prin `accentMix < 0` în `scene.frag`, iar la final se aplică un boost temporar (`+10%..+20%` timp de `25 s`).
7. **Standardizarea asset-urilor și separarea sRGB / Liniar**: Scripturile `generate_f1_scene.py` și `generate_extra_assets.py` (compatibile atât cu Blender `bpy` [8], cât și standalone Python + Pillow) generează geometrie curată, un singur material per `.obj` și texturi `.png` putere a lui 2. În `Model3D::ReadTextureFromFile()`, texturile `diffuse`/`ambient` sunt încărcate ca `GL_SRGB8_ALPHA8`, iar hărțile `specular`/`roughness`/`normal`/`ao` ca `GL_RGBA8` liniar (diferențiate și în cache-ul `loadedTextures`), prevenind dubla conversie gamma a reflexiilor specular.

---

### 4.2. Modelul grafic

Pipeline-ul complet de randare executat în `renderScene(float dt)` respectă următoarea succesiune de pași:

1. **Pregătirea proiecției (TAA Jitter & Cer)**:
   - Dacă `taaEnabled` este activ, matricea `projection` primește un decalaj sub-pixel din secvența Halton în 8 pași.
   - `updateSky(dt)` actualizează direcția soarelui/lunii și `dayFactor`; `updateLightSpaceMatrix()` recalculează proiecția ortografică a umbrei.
2. **Pasul de adâncime — Shadow Pass (`renderShadowPass()`)**:
   - Se leagă `shadowFBO` (`2048×2048`), se folosesc shaderele `shaders/depth.vert` + `shaders/depth.frag`, și se randează întreaga scenă (elemente statice, containere, turn, `pit_box`, cei 4 mecanici, pinii instanțiați cu `pineAllInstanceVBO` și monoposturile) cu `glCullFace(GL_FRONT)` pentru prevenirea *shadow acne*, respectiv fără culling pentru `billboards`, `trees` și `crowd`.
3. **GPU Frustum Culling & Forward+ Light Clustering**:
   - `cullPines(cullVP)` rulează compute shader-ul `shaders/cull.comp` și scrie instanțele vizibile în `pineVisibleVBO` + `pineDrawArgs`.
   - `updateLighting()` populează SSBO-urile (`binding = 4..7`) pentru o grilă de `16 × 10` tile-uri pe ecran (maxim `32` lumini/tile) cu cele `6` reflectoare, `120` lumini de pistă și `1` beacon luminos al Pit Box-ului.
4. **Pasul principal de geometrie în HDR (`hdrFBO`)**:
   - Se randează toate obiectele folosind `shaders/scene.vert` și `shaders/scene.frag` în două ținte `GL_RGBA16F` (`hdrColorTex` și `hdrBrightTex`) cu `hdrDepthTex` (`GL_DEPTH_COMPONENT24`).
   - **Transformări spațiale**: Fiecare obiect aplică transformarea $M_{\text{clip}} = P \cdot V \cdot M$, cu $N = (\text{mat3})(M^{-1})^T$ (`normalMatrix`). Pentru roțile monoposturilor (`updateCarTransforms()`), fiecare roată centrată la origine suferă transformarea compusă:
     $$M_{\text{roată}} = M_{\text{car}} \cdot S_{\text{scale}} \cdot T(\text{wheelCenter}_i) \cdot R_y(\text{steerAngle}) \cdot R_{\text{axle}}(\text{wheelSpin})$$
     unde bracajul $R_y$ se aplică doar roților față (`i < 2`), asigurând pivotarea exactă în jurul centrului roții ($T \cdot R \cdot T^{-1}$ față de poziția de montaj).
   - **Iluminare Blinn-Phong cu surse multiple**: `scene.frag` combină componenta ambientală, lumina direcțională globală (lună/soare, umbrită prin PCF 3×3), până la `32` lumini locale punctiforme din tile-ul curent (`1 / (1 + 0.02d + 0.0016d²)`) și lumina spot a monopostului focalizat (`spotInnerCos = cos(16°)`, `spotOuterCos = cos(28°)`), plus contribuția emisivă HDR pentru stopul spate al mașinilor și semaforul Pit Box (`emissiveColor`). Pentru suprafețele `track`, `curbs`, `barriers` și `pit_building` se aplică opțional *single-step parallax mapping* pe baza hărții speculare.
   - **Skybox și Efecte atmosferice**: `renderSkybox()` desenează cubul cerului procedural (`shaders/skybox.frag`). Dacă ploaia este activă, `updateRain()` actualizează cele `2000` de segmente (`GL_LINES`) influențate de vânt sinusoidal, iar `updateRainParticles()` generează stropi pe asfalt și spray în spatele roților (`GL_POINTS`), crescând progresiv `trackWetness`. Ceața este calculată exponențial la pătrat în `scene.frag`: $f = 1 - e^{-(\rho \cdot d)^2}$.
   - **Cele 4 moduri de vizualizare**: `Solid` (`GL_FILL`, tasta `1`), `Wireframe` (`GL_LINE`, tasta `2`), `Point` (`GL_POINT` cu `glPointSize(3.0f)`, tasta `3`) și comutatorul `Flat / Smooth shading` (`4`, care în `scene.frag` calculează normala feței prin `cross(dFdx(fPosition), dFdy(fPosition))`).
5. **Post-procesare (`postProcess()`)**:
   - **SSR (`ssr.frag`)**: reflexii *screen-space* pe asfaltul umed folosind adâncimea și aproximația Fresnel, modulate de `trackWetness`.
   - **TAA (`taa.frag`)**: acumulare temporală cu reproiecție bazată pe *velocity buffer* per-obiect (`hdrVelocityTex`, `GL_RG16F`) cu dilatare 3×3 pe adâncimea cea mai mică (*closest-depth dilation*) și *neighborhood clamping* 3×3.
   - **Volumetric Light Shafts (`volumetric.frag`)**: raymarching în 12 pași la jumătate de rezoluție (`volWidth × volHeight`) prin harta de umbre.
   - **Bloom (`blur.frag`)**: 2 iterații de blur Gaussian separabil ping-pong pe `hdrBrightTex`.
   - **Compunere finală (`postprocess.frag`)**: combină scena, *motion blur* direcțional pe 8 eșantioane din *velocity buffer*-ul per-obiect, *light shafts*, *bloom*, aplică tone mapping **ACES Filmic** și corecție gamma `1/2.2` în framebuffer-ul implicit (`0`).
6. **Interfața Dear ImGui**: desenată peste imaginea finală cu `GL_FILL`.

---

### 4.3. Structuri de date

Principalele structuri de date definite în `main.cpp` și `Mesh.hpp` sunt:

| Structură | Fișier | Câmpuri principale și rol |
|---|---|---|
| `gps::Vertex` | `Mesh.hpp` | `Position`, `Normal`, `TexCoords` (`glm::vec3`, `glm::vec3`, `glm::vec2`) — datele per-vertex transmise în `VBO`. |
| `gps::Texture` | `Mesh.hpp` | `id` (`GLuint`), `type` (`diffuseTexture`, `specularTexture`, `ambientTexture`), `path`. |
| `gps::Material` | `Mesh.hpp` | `ambient`, `diffuse`, `specular` (`glm::vec3`). |
| `gps::Buffers` | `Mesh.hpp` | Identificatorii OpenGL `VAO`, `VBO`, `EBO`, `instanceVBO`. |
| `Aabb` | `main.cpp` | `min`, `max` (`glm::vec3`) — cutii de coliziune încărcate din `scene_coords.json` pentru bariere, panouri, clădiri și stâlpii arcului de start. |
| `PointLight` | `main.cpp` | `position`, `color` (`glm::vec3`), `radius` (`float`) — utilizată pentru luminile pistei și transmisă în SSBO-urile Forward+. |
| `SceneCoords` | `main.cpp` | `carStart`, `carForward`, `wheelAxle`, `lightHeads[6]`, `wheelCenters[4]`, `waypoints` — coordonatele geometrice ale scenei din `scene_coords.json`. |
| `SceneAsset` | `main.cpp` | `name` (`std::string`), `model` (`gps::Model3D`), `transform` (`glm::mat4`). |
| `TireCompoundInfo` | `main.cpp` | `name`, `color` (`glm::vec3`), `speedMultiplier` (`float`) — cele 4 compoziții de pneuri (`Soft`, `Medium`, `Hard`, `Inter`). |
| `CarSnapshot` | `main.cpp` | `position`, `yaw`, `roll`, `pitch`, `steerAngle`, `wheelSpin` — stare salvată pentru interpolarea la pas fix (`FIXED_DT = 1/120 s`). |
| `CarState` | `main.cpp` | `pose`, `renderPose`, `bodyTransform`, `wheelTransforms[4]`, `velocity`, `speed`, `cruiseSpeed`, `distance`, `yaw`, `aiLane`, `overtakeTimer/Lane/Target`, `defendTimer/Cooldown/Lane`, `liveryIndex`, `tireCompound`, `nextTireCompound`, `pitStopActive`, `pitStopTimer`, `tireBoostTimer`, `manual`, `prev`. |
| `CarSetup` | `main.cpp` | Configurația inițială a fiecărui monopost (`speed`, `laneOffset`, `gridOffset`, `accentColor`, `accentMix`, `liveryIndex`, `tireCompound`). |
| `RainParticle` | `main.cpp` | `position`, `velocity`, `life`, `maxLife`, `size`, `kind` (`0` = strop pe asfalt, `1` = spray de la roți). |

**Buffere OpenGL principale**:
- `shadowFBO` + `shadowMap` (`GL_DEPTH_COMPONENT24`, `2048×2048`).
- `hdrFBO` (`hdrColorTex`, `hdrBrightTex` `GL_RGBA16F`, `hdrVelocityTex` `GL_RG16F`, `hdrDepthTex` `GL_DEPTH_COMPONENT24`), `ssrFBO`, `taaFBO[2]`, `volFBO`, `blurFBO[2]`, `quadVAO/quadVBO`.
- Forward+ SSBOs (`binding = 4..7`): `lightPosSSBO`, `lightColorSSBO`, `tileCountSSBO`, `tileIndexSSBO`.
- GPU Culling SSBOs (`binding = 0..2` în `cull.comp`): `pineAllInstanceVBO`, `pineVisibleVBO`, `pineDrawArgs` (`GL_DRAW_INDIRECT_BUFFER`).
- `rainVAO/VBO`, `rainParticleVAO/VBO`, `skyboxVAO/VBO`.

---

### 4.4. Ierarhia de clase

Aplicația utilizează o arhitectură modulară orientată pe obiecte în spațiul de nume `gps`, orchestrată de `main.cpp`:

```text
main.cpp (Orchestrare scenă, fizică/AI, Pit Stop, Forward+, Shadow & PostFX, ImGui)
 ├── gps::Window       (Window.h / Window.cpp)   — Inițializare GLFW + error callback, context OpenGL 4.3, GLEW
 ├── gps::Camera       (Camera.hpp / Camera.cpp) — Cameră 3D (Free Cam, view matrix lookAt, rotate yaw/pitch, move)
 ├── gps::Shader       (Shader.hpp / Shader.cpp) — Încărcare, compilare și linkare shadere vertex/fragment și compute
 └── gps::Model3D      (Model3D.hpp / Model3D.cpp)
      ├── tiny_obj_loader                         — Parsare fișiere .obj/.mtl
      ├── stb_image                               — Încărcare .png (sRGB pt. culoare, liniar GL_RGBA8 pt. specular/etc.)
      └── gps::Mesh    (Mesh.hpp / Mesh.cpp)      — Gestionare VAO/VBO/EBO/instanceVBO și Draw / DrawInstancedIndirect
```

- **`gps::Window`**: încapsulează `GLFWwindow*` și `WindowDimensions`; înregistrează `glfwSetErrorCallback` înainte de `glfwInit()`, configurează profilul OpenGL Core, sRGB și MSAA 4x și inițializează GLEW [2, 3].
- **`gps::Camera`**: menține poziția, direcțiile locale (`cameraFrontDirection`, `cameraRightDirection`, `cameraUpDirection`) și unghiurile `yaw`/`pitch` (limitat la `[-89°, 89°]`), furnizând matricea `glm::lookAt` [4].
- **`gps::Shader`**: citește sursele GLSL, verifică erorile de compilare/linkare și suportă atât programe grafice (`loadShader`), cât și compute shadere (`loadComputeShader`).
- **`gps::Model3D`**: încarcă modele `.obj` prin `tiny_obj_loader` [6], gestionează cache-ul `loadedTextures` (separat după calea fișierului și spațiul de culoare sRGB vs. liniar) prin `stb_image` [7] și propagă comenzile de desenare și configurare a instanțelor către obiectele `gps::Mesh`.
- **`gps::Mesh`**: configurează atributele de vertex (`0`: poziție, `1`: normală, `2`: coordonate UV, `3..6`: matrice `mat4` per instanță cu `glVertexAttribDivisor`) și execută desenarea standard, instanțiată sau indirectă.

---

## 5. Prezentarea interfeței grafice utilizator / manual de utilizare

### Compilare și rulare

Proiectul utilizează un `Makefile` standard în rădăcină:

```bash
# Compilare completă (binar: ./opengl_app)
make

# Compilare și rulare imediată
make run

# Curățare fișiere obiect și binar
make clean
```

### Panoul de control Dear ImGui (`F1 Night Control`)

La pornire, panoul ImGui este afișat în colțul stânga-sus (poate fi ascuns/afișat oricând cu tasta **`H`**):

1. **Informații curente**: FPS, timp de cadru (`ms`), modul activ al camerei (`Free Cam`, `Chase Camera`, `Drive Mode`, `Presentation Tour`) și viteza monopostului focalizat (`m/s`).
2. **Render Mode**: butoane radio `Solid`, `Wireframe`, `Point` și bifa `Flat shading`.
3. **Lighting & Atmosphere**: bife pentru `Moon (directional)`, `Floodlights (point)`, `Track lights (120)`, contorul `Pines drawn: X / 204`, bife pentru `Car spotlight`, `Rain`, `Fog`, slidere pentru `Fog density` (`0.0–0.01`), `Exposure` (`0.2–4.0`), `Bloom` + `Bloom strength` (`0.0–3.0`), `Sky time` (`0–24 h`) și bifa `Animate sky`.
4. **Post FX**: bife pentru `SSR`, `TAA`, slider `Motion blur` (`0.0–1.0`), `Light shafts` + `Shaft strength` (`0.0–3.0`) și `Parallax`.
5. **Driving & Pit Stop**: afișează `Wetness`, `Car #`, slider-ul **`AI Pace`** (`0.75x – 1.30x`), compoziția curentă `Tires` cu indicator de culoare și `Next`, `Pit Status`, bara de progres `Pit Stop` (`0%–100%`), cronometrul de `Fresh Tire Boost` și butoanele **`Send Car to Pit Box (G)`**, **`Cycle Next Tire`** și **`Reset Pit`**.
6. **Animations & Camera**: butoanele `Pause/Resume Animations`, `Reset Car`, `Chase Camera` și `Presentation Tour`.

### Tabel complet de taste și controale

| Tastă / Control | Mod activ | Acțiune |
|---|---|---|
| `W` / `A` / `S` / `D` | Free Cam | Deplasare înainte / stânga / înapoi / dreapta (când UI este ascuns prin `H`) |
| `Mouse` | Free Cam | Rotire cameră (*yaw* / *pitch*) când cursorul este capturat |
| `Left` / `Right Shift` | Free Cam | Multiplică viteza camerei de `3x` |
| `W` / `S` | Drive Mode | Accelerație / frână (menținerea `S` `0.2 s` la oprire cuplează marșarierul) |
| `A` / `D` | Drive Mode | Bracaj roți față stânga / dreapta |
| `Left` / `Right Shift` | Drive Mode | Frână de mână (supravirare controlată / drift) |
| `C` | Oricare | Activează / dezactivează `Drive Mode` pe monopostul focalizat |
| `V` | Oricare | Activează / dezactivează `Chase Camera` |
| `P` | Oricare | Pornește / oprește turul orbital de prezentare (`Presentation Tour`) |
| `B` | Non-Drive Mode | Comută focalizarea (spotul și camera) între cele 4 monoposturi |
| `R` | Oricare | Resetează monopostul focalizat pe cel mai apropiat punct al pistei |
| `E` | Oricare | Pornește secvența de Pit Stop dacă mașina este în zona boxelor |
| `G` | Oricare | Trimite instantaneu monopostul focalizat în Pit Box și începe Pit Stop-ul |
| `Space` | Oricare | Pune pe pauză / reia mișcarea mașinilor |
| `H` | Oricare | Afișează / ascunde panoul Dear ImGui și eliberează/capturează cursorul |
| `Tab` | UI ascuns | Capturează / eliberează cursorul mouse-ului |
| `1` / `2` / `3` | Oricare | Mod randare: `Solid` (`GL_FILL`) / `Wireframe` (`GL_LINE`) / `Point` (`GL_POINT`) |
| `4` | Oricare | Comută între `Smooth` și `Flat shading` |
| `K` / `L` | Oricare | Activează / dezactivează reflectoarele (`Floodlights`) / farul mașinii (`Spotlight`) |
| `F` / `-` / `=` | Oricare | Activează / dezactivează ceața / scade / crește densitatea ceții |
| `O` / `[` / `]` | Oricare | Activează / dezactivează Bloom / scade / crește expunerea (`Exposure`) |
| `T` | Oricare | Ciclează ora cerului (`0.5h` noapte, `6.2h` răsărit, `12.0h` zi, `18.3h` apus) |
| `Z` / `X` | Oricare | Micșorează / mărește scara monopostului focalizat (`0.5x – 2.0x`) |
| `Esc` | Oricare | Închide aplicația |

*(Notă: când interfața ImGui este vizibilă, tastele `1–4`, `H` și `Esc` rămân active, iar navigarea `WASD` este blocată pentru a evita mișcarea accidentală în timpul editării setărilor.)*

---

## 6. Concluzii și dezvoltări ulterioare

Proiectul demonstrează integrarea coerentă a unui simulator 3D complet în OpenGL modern, combinând geometria procedurală și modelarea 3D (monoposturi F1 detaliate cu 3 livery-uri, tribună populată, panouri publicitare cu branduri reale inclusiv UTCN și LIDL, zonă de boxe cu mecanici animați) cu tehnici avansate de iluminare și post-procesare în timp real (Forward+ tiling, PCF shadows, HDR + Bloom + ACES, SSR, TAA, Light Shafts, GPU frustum culling).

Separarea clară a spațiilor de culoare (`GL_SRGB8_ALPHA8` pentru texturile de culoare și `GL_RGBA8` liniar pentru hărțile non-culoare), verificările explicite ale framebuffer-elor și corectarea coliziunilor AABB la arcul de start asigură o execuție stabilă și o experiență fluidă la `120 Hz` pentru fizica vehiculelor.

**Direcții viitoare de dezvoltare**:
- **Sistem audio 3D dinamic** (ex. folosind `miniaudio` [15] sau `OpenAL`): sintetizarea turației motorului V6 turbo-hibrid în funcție de viteză, sunet de pistoale pneumatice la Pit Stop, sunet de ploaie și coliziuni spațializate.
- **Vedere cockpit (First-Person Helmet Cam)** și volan funcțional cu telemetrie integrată.
- **Sistem de cronometrare pe tururi (*Lap Timer*) și clasament live** în panoul ImGui cu detecția trecerii liniei de start/finish și penalizări la depășirea limitei pistei.

---

## 7. Referințe

1. Khronos Group, *OpenGL 4.3 Core Profile Specification & OpenGL Shading Language (GLSL)*, https://www.khronos.org/opengl/
2. *GLFW: Multi-platform library for OpenGL, OpenGL ES, Vulkan, window and input*, https://www.glfw.org/
3. *GLEW: The OpenGL Extension Wrangler Library*, https://glew.sourceforge.net/
4. *GLM: OpenGL Mathematics*, https://github.com/g-truc/glm
5. Omar Cornut, *Dear ImGui: Bloat-free Graphical User Interface for C++*, https://github.com/ocornut/imgui
6. Syoyo Fujita, *tinyobjloader: Tiny but powerful single file wavefront obj loader*, https://github.com/tinyobjloader/tinyobjloader
7. Sean Barrett, *stb_image.h: Single-file public domain image loader*, https://github.com/nothings/stb
8. *Blender Foundation — Blender 4.2 LTS & Python API (`bpy`)*, https://www.blender.org/
9. *Poly Haven — Public Domain 3D Assets & PBR Textures*, https://polyhaven.com/
10. Universitatea Tehnică din Cluj-Napoca (UTCN), *Sisteme de Prelucrare Grafică (SPG) — Suport de curs și lucrări de laborator (OpenGL, Modelare 3D, Iluminare Blinn-Phong, Shadow Mapping, Post-procesare)*.
11. Edwin Catmull, Raphael Rom, *A Class of Local Interpolating Splines*, Computer Aided Geometric Design, 1974 (interpolare Catmull-Rom pentru traseul circuitului).
12. James F. Blinn, *Models of Light Reflection for Computer Synthesized Pictures*, ACM SIGGRAPH Computer Graphics, 1977 (modelul de reflexie Blinn-Phong).
13. Gil Gribb, Klaus Hartmann, *Fast Extraction of Viewing Frustum Planes from the World-View-Projection Matrix*, 2001 (utilizat în `shaders/cull.comp`).
14. Krzysztof Narkowicz, *ACES Filmic Tone Mapping Curve*, 2016 (curba de tone mapping din `shaders/postprocess.frag`).
15. David Reid, *miniaudio — Single file audio playback and capture library* (propunere pentru extinderea audio în dezvoltări ulterioare), https://miniaud.io/
