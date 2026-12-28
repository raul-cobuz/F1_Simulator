#import "doc-template.typ": doc-layout, note-box

#show: doc-layout.with(
  title: "Simulator 3D Formula 1 Multi-Circuit",
  subtitle: "Documentație tehnică a aplicației OpenGL 4.1 — arhitectură, fizică, sisteme de cursă, Instant Replay și pipeline grafic",
  version: "Proiect SPG | Sezon 2026 | C++17 & OpenGL 4.1 Core",
  author: "Cobuz Raul — Grupa 30231",
  logo: image("utcn-logo.svg", width: 46mm),
)

#set table(
  stroke: 0.5pt + rgb("#e2dada"),
  inset: (x: 7pt, y: 5pt),
  fill: (_, y) => if y == 0 { rgb("#bf0000") } else if calc.odd(y) { rgb("#faf7f7") } else { white },
)
#show table.cell.where(y: 0): set text(fill: white, weight: "bold", size: 9.2pt)
#show table.cell: set text(size: 9pt)
#show figure: set block(breakable: false)

#show heading.where(level: 3): it => block(
  above: 0.85em,
  below: 0.35em,
  sticky: true,
  breakable: false,
)[
  #set text(size: 10.8pt, weight: "bold", fill: rgb("#16181d"))
  #it
]

= Cuprins

#outline(title: none, indent: 1.4em, depth: 3)
#pagebreak()

= Prezentarea temei

Proiectul reprezintă un simulator interactiv 3D de Formula 1 (sezonul 2026), dezvoltat în *C++17* peste specificația *OpenGL 4.1 Core Profile* [1]. Scopul aplicației este simularea în timp real a unei grile complete de *20 de monoposturi* (10 echipe) pe trei circuite reale — *Autodromo Nazionale Monza*, *Silverstone Circuit* și *Circuit de Monaco* — îmbinând randarea grafică în timp real cu fizica vehiculului, reguli de cursă și interacțiune directă prin interfață grafică.

Stiva tehnologică este aleasă pentru execuție nativă și portabilitate pe *Linux*, *Windows* și *macOS*:
- *Grafică și ferestre*: OpenGL 4.1 Core [1], *GLFW 3* [2] pentru context, fereastră și intrare, *GLEW* [16] pentru încărcarea extensiilor pe Linux/Windows și *GLM* [3] pentru algebra liniară.
- *Interfață utilizator*: *Dear ImGui* [4] pentru meniu, HUD de telemetrie și panoul de control live.
- *Active și formate*: *tinyobjloader* [5] pentru modele `.obj`/`.mtl`, *stb_image* [6] pentru texturi `.png`, *nlohmann/json* [8] pentru coordonatele și catalogul circuitelor, respectiv scripturi *Python 3* [12] (*NumPy* [13], *Pillow* [14]) pentru generarea offline a scenelor.
- *Audio*: *miniaudio* [7] pentru sinteza audio în timp real.

Aplicația își asumă explicit câteva limite de proiectare pentru a păstra compatibilitatea cu OpenGL 4.1 Core (versiunea maximă suportată nativ pe macOS) și bugetul de timp real la 20 de mașini: nu utilizează compute shadere sau SSBO-uri din OpenGL 4.3, nu calculează iluminare globală reală (GI), generează umbre dinamice doar pentru lumina direcțională și folosește geometrie și texturi pregătite offline, fără un pipeline PBR complet cu *normal maps*.

= Scenariul

== Descrierea scenei și a obiectelor

Fiecare circuit este descris printr-un profil geografic preluat din setul de date *f1-circuits* (licență MIT) [9, 10, 11], stocat în fișiere `tracks/*_lonlat.json`, catalogat în `tracks/circuits.json` [8] și transformat offline în geometrie OpenGL prin `generate_f1_scene.py`, `generate_extra_assets.py`, `generate_circuit.py` și `generate_monaco.py` [12, 13, 14].

#table(
  columns: (auto, auto, auto, auto, 1fr),
  table.header([Circuit], [Eveniment], [Lungime], [Tururi], [Particularități în scenă]),
  [*Monza* [9]], [`ITALIAN GRAND PRIX`], [`5 793 m`], [`53`], [Șicanele Rettifilo, Roggia și Ascari, Lesmo 1 & 2, pădure de pini instanțiată (`pineForest: true`), panouri de frânare 150/100/50 m și pasaj istoric.],
  [*Silverstone* [10]], [`BRITISH GRAND PRIX`], [`5 891 m`], [`52`], [Secțiunea Maggotts–Becketts–Chapel și zonă DRS pe Hangar Straight (fracțiuni de tur `0.18 -> 0.202 -> 0.298`).],
  [*Monaco* [11]], [`MONACO GRAND PRIX`], [`3 337 m`], [`78`], [Traseu stradal îngust (`10.4 m`), elevație 3D (`hasElevation`), decor urban `riviera`, palmieri și tunel iluminat (`tunnel_lights`, `tv_tunnel`).],
)

În scenă, pista este definită de o secvență închisă de puncte `waypoints_gl` din `scene_coords.json` [8]. În jurul traseului sunt dispuse următoarele obiecte 3D:
- *Pista, vibratoarele și barierele* (`track.obj`, `curbs.obj`, `barriers.obj`): asfaltul are jumătate de lățime `trackHalfWidth = 7.0 m` (`5.2 m` la Monaco), bordat de vibratoare de `1.5 m` (`KERB_WIDTH`) și bariere continue cu deschidere controlată în dreptul liniei boxelor.
- *Portalul de start/sosire* (`start_bridge.obj`): traversează pista principală la `X = 0`, având grinda superioară (`Y >= 8.0 m`) separată geometric și în cutiile de coliziune față de cei doi stâlpi laterali (`start_bridge_pillars`), lăsând traseul liber pe sub arc.
- *Linia boxelor și cele 10 stații Pit Box* (`pit_building.obj`, `pit_box.obj`, `pit_mechanic.obj`, `containers.obj`): fiecare dintre cele 10 echipe (`TEAMS`) primește un garaj dedicat (`pitStations[0..9]`), marcat pe asfalt și deservit de o consolă LED și 4 mecanici animați.
- *Tribune, spectatori, panouri și vegetație* (`grandstand.obj`, `crowd.obj`, `cornerCrowds`, `billboards.obj`, `tower.obj`, `light_poles.obj`, `trees.obj`, `pine_tree.obj`): tribunele populează linia dreaptă și virajele, panourile perimetrale includ branduri reale (precum UTCN, LIDL, Pirelli, Brembo, Shell, Red Bull, Monster Energy, Michelin), iar `6` stâlpi de nocturnă (`18.3 m`) și `120` lumini de pistă asigură iluminarea nocturnă.
- *Cele 20 de monoposturi F1 și Safety Car* (`carBodies`, `carFrontWings`, `carHelmets`, `carDrsFlaps`, `carWheels`, `paceCarAsset`): fiecare mașină are aripa față detașabilă la impact, cască de pilot, clapetă DRS articulată și 4 roți centrate la origine cu bandă colorată dinamic după compoziția pneului.
- *Coliziunile geometrice*: barierele și clădirile sunt reprezentate prin cutii `Aabb` în `scene_coords.json` (`colliders`). Atât vehiculele, cât și camera *Free Cam* (`cameraBlocked()`) se testează împotriva acestor volume, ignorând cutiile suspendate (`box.min.y > 1.8f`, cum este grinda portalului de start).

#figure(
  image("screenshots/monaco_zi.png", width: 88%),
  caption: [Circuit de Monaco — traversarea tunelului iluminat, cu reflexii pe asfalt și *Live Timing*.],
)

== Funcționalități

La nivel de utilizator, simulatorul oferă următoarele capabilități:
- *Sesiuni de cursă și calificări*: *Free Practice* (explorare liberă, schimbare mașină focalizată pe `B`, resetare pe `R`), *Basic Grid Order* (start direct P1–P20), *One-Shot Qualifying* (1 tur lansat pe pistă liberă, cu ceilalți 19 piloți randați ca *ghost cars* translucide fără coliziune) și *Knockout Qualifying* (`Q1` 20 mașini -> `Q2` 15 -> `Q3` Top 10 pentru Pole Position).
- *Procedura de start cu 5 lumini*: pe grilă, utilizatorul dozează accelerația `W` pe bara LED de turație (`9 375 – 11 015 RPM`) și poate alege ambreiaj automat sau manual (`Left Ctrl`; eliberarea prematură aduce `+5 s` penalizare pentru *Jump Start*).
- *Cinci moduri de cameră*: *Free Cam* (`WASD` + mouse), *Chase Camera*, *Cockpit Camera* (cu mișcare a capului și privire laterală pe `←`/`→`), *T-Cam* (ciclare prin `V`) și *Presentation Tour* (`P`, tur orbital în afara cursei), plus camera orbitală din meniu.
- *Control manual (`Drive Mode`, `C`) și asisturi*: accelerație, frână/marșarier, direcție, frână de mână (`Shift`), cutie automată sau manuală în 8 trepte (`Up`/`Down`), *DRS* (`Q`), *ERS Boost* (`Left Alt`), limitator Pit Lane `80 km/h` (`M`), `ABS`, `Traction Control` (`Off`/`Medium`/`Full`) și *Dynamic Racing Line*.
- *Adversari AI și strategie*: mașinile autonome urmăresc virajele, folosesc *slipstream*, execută depășiri sau apărări de trasă și decid opririle la boxe (*undercut*, *overcut*, tranziție meteo).
- *Pit Stop interactiv și avarii*: oprirea în garajul echipei schimbă pneurile (între *Soft*, *Medium*, *Hard*, *Inter* și *Wet*), repară aripa față ruptă (`+4 s`) și execută eventualele penalizări (`+5 s`).
- *Race Control*: steaguri galbene pe 3 sectoare, *Virtual Safety Car* (`VSC`), *Safety Car* fizic pe circuit, *Red Flag* (cu restart de pe grilă), *Blue Flags* (`80 m`) și penalizări pentru depășiri sub galben, limite de pistă, viteză la boxe sau intrare pe boxe închise.
- *Vreme dinamică și ciclu zi–noapte*: tranziții între cer senin, burniță, ploaie puternică și uscare, prognoză pe 3 minute, umezire progresivă a asfaltului și 4 momente ale zilei (`T`).
- *Audio în timp real și Team Radio*: sintetizare de motor, patinaj, ploaie, pistol pneumatic, efect Doppler și mesaje radio pe ecran (`I` pentru raport rapid, opțional voce pe Linux) prin *miniaudio* [7].
- *Instant Replay (`F4`)*: reluarea ultimelor `12 s` din orice sesiune activă sau încheiată, cu camere TV automate pe marginea circuitului, derulare în timp, pauză și *slow-motion* `0.5x`.

#figure(
  image("screenshots/grand_prix_grid.png", width: 88%),
  caption: [Procedura de start pe grila Monza — semafor cu 5 lumini, bară RPM și *Team Radio*.],
)

= Detalii de implementare

== Funcții și algoritmi

*Interpolarea traseului (`Track.cpp`)*: `buildPath()` interpolează punctele de control `waypoints_gl` prin spline Catmull-Rom cubice (`catmullRom()`, `catmullRomTangent()`), eșantionează lungimea arcului în `splineArc` și activează modul cu elevație `hasElevation` dacă diferența de înălțime pe Y depășește `0.25 m`. Funcțiile `nearestSplineDistance()` și `nearestSplineDistanceNear()` proiectează poziția vehiculelor pe spline pentru calculul progresului în cursă, al sectoarelor (`SECTOR_END_T`) și al suprafeței de contact (`trackSurfaceAt()`).

*Bucla de simulare și fizica vehiculului (`main.cpp`, `CarPhysics.cpp`)*: Simularea avansează prin acumulator cu pas fix `FIXED_DT = 1/120 s` (maxim `8` pași per cadru, sau `24` la *Fast-Forward 8x* spre boxe). Între pași, `interpolateCarRenderState()` calculează poza vizuală din `CarSnapshot` și `CarState`. Modelul de propulsie în 8 trepte (`GEAR_REDLINE_SPEED` de la `28.0 m/s` la `101.5 m/s`, ralanti `3 800 RPM`, schimbare `11 500 RPM`, limitator `12 200 RPM`, tăiere cuplu `0.055 s`) combină masa dinamică (`798 kg` uscat + până la `110 kg` combustibil), rezistența aerodinamică modulată de `DRS` (`DRS_DRAG_FACTOR = 0.80`) și aportul `ERS` (`6.5 m/s²`).

*Modelul termic al pneurilor și avariile (`CarPhysics.cpp`)*: `updateTires()` actualizează per roată temperaturile de suprafață (`surfaceTemp`) și miez (`coreTemp`), uzura, *graining*-ul, *blistering*-ul și murdărirea la ieșirea în decor (`sampleTireContacts()`). Aderența se obține prin interpolarea curbei din `TIRE_COMPOUNDS` în funcție de umezeala pistei și fereastra termică (`temperatureGrip()`). Coliziunile sunt rezolvate în `resolveStaticCollisions()`, `resolveAiImpacts()` și `resolveCarCollisions()` pe 3 cercuri/puncte de eșantionare ale șasiului; impacturile puternice generează avarii la aripa față (`frontWingDamage`), podea (`floorDamage`) și pană (`carcassDamage = 1.0`).

*AI, strategie și Race Control (`Race.cpp`, `PitStop.cpp`, `RaceControl.cpp`)*: Mașinile AI estimează viteza sigură în viraje prin *lookahead* multi-punct pe curbură, calculează beneficiul de *slipstream* și schimbă trasa pentru depășiri sau apărare. `decideAiStop()` evaluează opririle pentru *undercut*, *overcut*, avarii sau schimbare la pneuri de ploaie pe baza prognozei meteo. `updateRaceControl()` monitorizează mașinile oprite/încete și comută automat între `Green`, `VSC` (referință `24 m/s`), `SafetyCar`, `Returning` și `Red`, în timp ce `updateCarPitStop()` animează cei 4 mecanici prin `computePitMechanicTransforms()`.

*Vreme, audio și Instant Replay (`WeatherDirector.hpp`, `RaceAudio.cpp`, `Replay.cpp`)*: `WeatherDirector::advance()` evoluează exponențial precipitațiile și umezeala pistei (`rain`, `wetness`), iar `forecast()` simulează pe o copie a stării următoarele `6` ferestre a câte `30 s`. `RaceAudio` sintetizează procedural formele de undă și aplică atenuarea cu distanța și factorul Doppler pentru camerele externe. `Replay::recordTick()` salvează câte un cadru la fiecare `4` tick-uri (`30 Hz`, maxim `361` cadre = `12 s`) în `std::deque<Frame> history`; la redare, `buildCameras()` generează camere TV la `~60 m` (adaptate pentru `coords.tvTunnel` în tunelul Monaco), iar `sample()` alege camera neblocată (`shotObstructed()`) cu histerezis de `-10.0` și FOV adaptiv `25°–55°`.

=== Soluții posibile

Pentru subsistemele principale au fost analizate următoarele alternative:
1. *Reprezentarea traseului*: spline Catmull-Rom vs. polilinie simplă între punctele brute (polilinia produce discontinuități de tangentă și vibrații în direcția AI/camerei).
2. *Pasul de simulare fizică*: pas fix (`1/120 s`) cu interpolare vs. pas variabil legat de `deltaTime` (pasul variabil devine instabil la scăderi de FPS și face coliziunile și cronometrajul nedeterministe).
3. *Iluminarea multiplă*: Forward+ pe tile-uri cu Texture Buffer Objects vs. forward clasic (buclă pe toate cele 137 de lumini în fiecare fragment) sau *Deferred Shading* (cost ridicat de memorie pentru G-buffer și complicații cu transparența *ghost cars*).
4. *Umbrele*: Shadow Map `2048×2048` cu filtrare PCF 3×3 vs. *ray tracing* (incompatibil cu OpenGL 4.1 Core și prea costisitor pentru randare în timp real fără hardware dedicat).
5. *Coliziunile*: puncte/cercuri pe șasiu + `Aabb` segmentate vs. motor fizic complet cu corpuri rigide triunghi-cu-triunghi (complexitate și latență inutile pentru un simulator pe circuit cu 20 de mașini).
6. *Ploaia și spray-ul*: particule și segmente 3D (`GL_LINES` + `GL_POINTS`) vs. efect exclusiv 2D în shader (lipsit de paralaxă la mișcarea camerei și fără spray localizat în spatele roților).
7. *Modelul de umezeală și prognoza*: automat de stare exponențial cu simulare rapidă pe copie (`forecast()`) vs. tranziție liniară instantanee sau date statice fără prognoză.
8. *Instant Replay*: buffer circular de *snapshot*-uri complete (`12 s` la `30 Hz`) vs. reluare bazată pe jurnal de evenimente/inputuri (replay-ul pe evenimente necesită determinism strict al întregii fizici și nu permite *seek* instantaneu înainte/înapoi la orice moment).
9. *Interfața grafică*: *Dear ImGui* [4] vs. sistem UI propriu desenat manual cu quad-uri și bitmap-uri de font (cost mare de dezvoltare pentru tabele de timing, grafice și ferestre interactive).

=== Motivarea abordării alese

Deciziile luate răspund simultan constrângerilor de portabilitate, performanță și mentenabilitate:
- *Compatibilitate OpenGL 4.1 Core și macOS [1]*: evitarea compute shaderelor și a SSBO-urilor permite rularea identică pe Linux, Windows și macOS. Forward+ prin `GL_TEXTURE_BUFFER` și *frustum culling*-ul pe CPU pentru obiectele scenei obțin accelerarea dorită fără extensii OpenGL 4.3+.
- *Buget de timp real pentru 20 de monoposturi*: pasul fix la `120 Hz` păstrează stabilitatea powertrain-ului și a coliziunilor `Aabb`/cerc, iar gruparea spectatorilor într-un singur mesh și instanțierea pinilor mențin numărul de apeluri `Draw` la un nivel redus.
- *Separarea fizicii de randare*: `CarState` separă starea fizică (`pose`) de starea interpolată (`renderPose`), permițând atât interpolarea fluidă la orice rată de cadre, cât și reutilizarea exactă a funcției `interpolateCarRenderState()` în *Instant Replay*.
- *Robustețe și cost redus de implementare*: snapshot-urile circulare din `Replay` oferă *scrubbing* bidirecțional instantaneu și restaurare garantată a sesiunii live la `Esc`/`F4`, *Dear ImGui* [4] accelerează construirea HUD-ului și a uneltelor de diagnostic, iar `WeatherDirector` asigură consistența dintre prognoza afișată și evoluția reală a aderenței.

== Modelul grafic

Pipeline-ul de randare (`Rendering.cpp`, shadere GLSL `#version 410 core` [1]) procesează modele `.obj`/`.mtl` încărcate prin *tinyobjloader* [5] și texturi `.png` decodate prin *stb_image* [6]. Pentru corectitudinea spațiilor de culoare (`Model3D::ReadTextureFromFile()`), texturile de culoare (`diffuseTexture`, `ambientTexture`) sunt încărcate în format `GL_SRGB8_ALPHA8`, iar hărțile de proprietăți (`specular`, `roughness`, `normal`, `ao`) în format liniar `GL_RGBA8` cu mipmap-uri generate prin `glGenerateMipmap()`.

Fiecare obiect aplică transformarea spațială $M_"clip" = P dot V dot M$, cu matricea normalelor $N = ("mat3")(M^(-1))^T$. Pentru cele 4 roți centrate la origine ale fiecărui monopost (`updateCarTransforms()`), transformarea compusă este:

$ M_"roată" = M_"car" dot S_"scale" dot T("wheelCenter"_i) dot R_y("steerAngle") dot R_"axle"("wheelSpin") $

unde bracajul $R_y$ se aplică exclusiv roților din față (`i < 2`).

Pipeline-ul executat în `renderScene()` parcurge următoarele etape:
1. *TAA Jitter & Cer*: dacă `taaEnabled` este activ, matricea `projection` primește un decalaj sub-pixel din secvența Halton în 8 pași; `updateSky()` actualizează direcția luminii solare/lunare și `dayFactor`.
2. *Shadow Pass (`renderShadowPass()`)*: randează scena în `shadowFBO` (`2048×2048`, `GL_DEPTH_COMPONENT24`) folosind `shaders/depth.vert` și `shaders/depth.frag`, cu `glCullFace(GL_FRONT)` și `glPolygonOffset(2.0f, 4.0f)` pentru obiectele solide (fără culling pentru `billboards`, `trees`, `crowd`).
3. *Frustum Culling & Forward+ Clustering*: Pentru camera principală, reflexii și umbre se calculează separat cele șase plane de vizibilitate. Pentru fiecare mesh se testează cutia de încadrare în coordonate locale. Mesh-urile întinse sunt împărțite în grupuri de până la 128 de triunghiuri, iar intervalele vizibile adiacente sunt reunite pentru `glMultiDrawElements`. Pinii sunt filtrați individual înainte de desenarea instanțiată. `updateLighting()` clasifică până la `137` lumini punctiforme (`6` reflectoare, `120` lumini de pistă, `10` semafoare Pit Box, `1` beacon de start) într-o grilă de `16×10` tile-uri (maxim `32` lumini/tile) și încarcă `4` *Texture Buffer Objects* (`GL_TEXTURE_BUFFER`, unitățile `9..12`).
4. *Pasul principal HDR (`hdrFBO`)*: `shaders/scene.vert` și `shaders/scene.frag` scriu în 3 ținte (`hdrColorTex` `GL_RGBA16F`, `hdrBrightTex` `GL_RGBA16F` cu prag `smoothstep(0.8, 1.6, brightness)` și `hdrVelocityTex` `GL_RG16F`). Fragment shader-ul calculează iluminarea *Blinn-Phong* cu umbrire PCF 3×3 pentru lumina direcțională, luminile punctiforme din tile, spotul mașinii, *parallax mapping* opțional cu un singur pas pe baza hărții speculare și contribuții emisive HDR (stop ploaie/ERS pulsatoriu, LED-uri boxe, lumini tunel).
5. *Elemente translucide și atmosferă*: *ghost cars* în calificări (`objectAlpha = 0.30`), skybox procedural (`shaders/skybox.frag`), *Dynamic Racing Line* (`shaders/racing_line.vert/.frag`), `2 000` de linii de ploaie (`shaders/rain.vert/.frag`) și până la `3 000` particule de stropi/spray (`shaders/particles.vert/.frag`).
6. *Post-procesare (`postProcess()`)*: reflexii *Screen-Space Reflections* pe asfaltul umed (`shaders/ssr.frag`), ceață volumetrică, acumulare temporală *TAA* cu dilatare 3×3 pe adâncimea minimă (`shaders/taa.frag`), *Bloom* separabil Gaussian ping-pong (`shaders/blur.frag`) și compunere finală (`shaders/postprocess.frag`) cu *Motion Blur* pe 8 eșantioane, tone mapping *ACES Filmic* și corecție gamma `1/2.2`.

Ceața volumetrică folosește o grilă cu 64 de straturi distribuite logaritmic până la 1020 m. Shader-ul `shaders/volumetric.frag` calculează densitatea și iluminarea fiecărei celule în funcție de altitudine, ploaie și zgomot 3D. Lumina direcțională, luminile punctiforme și farul spot contribuie la dispersie. Shader-ul `shaders/fog_resolve.frag` integrează lumina și transmisia conform legii Beer–Lambert până la adâncimea fiecărui pixel. Pentru reflexiile planare, integrarea razei reflectate începe la suprafața pistei.

#figure(
  image("screenshots/wireframe_mode.png", width: 88%),
  caption: [Modul de randare *Wireframe* (`GL_LINE`, tasta `2`) pe circuitul Monaco.],
)

== Structuri de date

Principalele structuri de date verificate în fișierele sursă sunt prezentate mai jos:

#table(
  columns: (auto, auto, 1fr),
  table.header([Structură], [Fișier], [Câmpuri principale verificate și rol]),
  [`CarState`], [`GameTypes.hpp`], [Starea completă a monopostului: `pose`, `renderPose`, `bodyTransform`, `drsTransform`, `wheelTransforms[4]`, `speed`, `cruiseSpeed`, `gear`, `rpm`, `fuelKg`, `distance`, `yaw`, `steerAngle`, `roll`, `pitch`, `tires[4]`, `timing`, `rules`, `setup`, `strategy`, `frontWingDamage`, `floorDamage`, `pitRoute`, `pitStation`, `pitStopActive`, `pitStopTimer`, `prev`.],
  [`CarSnapshot`], [`GameTypes.hpp`], [Starea anterioară la `120 Hz` pentru interpolare: `position`, `yaw`, `roll`, `pitch`, `steerAngle`, `wheelSpin[4]`, `kerbHeight`, `kerbRoll`, `speed`, `drsAngle`, `progress`.],
  [`TireState`], [`GameTypes.hpp`], [Starea fiecărei roți: `surfaceTemp`, `coreTemp`, `wear`, `carcassDamage` (`1.0` = pană), `graining`, `blistering`, `heatExposure`, `dirt`, `contact` (`TrackSurface`).],
  [`GarageSetup`], [`GameTypes.hpp`], [Setări de garaj: `frontWing`, `rearWing`, `brakeBias`, `frontTyrePsi`, `rearTyrePsi`, `suspensionStiffness`, `differentialLock`.],
  [`RaceControl`], [`RaceControl.hpp`], [`ControlFlag flag` (`Green`, `VSC`, `SafetyCar`, `Returning`, `Red`), `elapsed`, `clearTime`, `restartTime`, `paceDistance`, `limits`, `incidentTime`, `vscDelta`, `infringements`, `outside`, `blue`.],
  [`WeatherDirector`], [`WeatherDirector.hpp`], [`dynamic`, `manualPhase`, `rate`, `rain`, `wetness`, `elapsed`, `duration[4]`, `sequence` și metoda `forecast()` (returnează `6` ferestre `ForecastWindow`).],
  [`Replay::Scene` / `Frame`], [`Replay.hpp` / `Replay.cpp`], [`Scene` (`phase`, `rain`, `wetness`, `skyHour`, `startLights`, `safetyCarVisible`, `safetyCar`, `raceClock`) și `Frame` (`scene`, `cars[20]`).],
  [`Replay::TvCamera`], [`Replay.cpp`], [Cameră TV de pe marginea circuitului: `distance`, `eye`, `inTunnel`.],
  [`SceneCoords`], [`GameTypes.hpp`], [Coordonate geometrice din JSON [8]: `carStart`, `carForward`, `wheelAxle`, `drsDetection`, `drsStart`, `drsEnd`, `lightHeads[6]`, `wheelCenters[4]`, `tvTunnel[2]`, `waypoints`.],
)

== Ierarhia de clase

Arhitectura proiectului este preponderent orientată pe date și module funcționale (structuri `POD`/stare și funcții libere grupate pe domenii în `game_core`), nu pe o ierarhie adâncă de moștenire OOP. În codul aplicației *nu există clase derivate prin moștenire*; relațiile dintre clasele existente din spațiul de nume `gps` (și `TeamRadio` / `SceneAsset`) sunt exclusiv relații de *compunere* și *utilizare*:

```text
main.cpp / Module (App, Assets, Rendering, Session, Race, PitStop, Replay)
 ├── gps::Window       (deține GLFWwindow* + WindowDimensions; GLFW/GLEW)
 ├── gps::Camera       (vectori locali + yaw/pitch; matrice lookAt GLM)
 ├── gps::Shader       (shaderProgram + cache uniformLocations/texturi)
 ├── SceneAsset        (compune name, gps::Model3D și glm::mat4 transform)
 │    └── gps::Model3D (compune vector<gps::Mesh>, vector<gps::Texture>)
 │         ├── tinyobjloader [5] + stb_image [6] (.obj/.mtl și .png)
 │         └── gps::Mesh (Vertex[], GLuint[], Texture[], Buffers)
 └── TeamRadio         (coadă pending, history, cooldown, speechProcess)
```

Descrierea claselor din nucleul grafic:
- *`gps::Window`* (`Window.h`/`Window.cpp`): încapsulează fereastra `GLFWwindow*` și dimensiunile ei; configurează contextul OpenGL 4.1 Core, MSAA 4x și framebuffer-ul sRGB prin GLFW [2] și inițializează GLEW [16] pe Linux/Windows.
- *`gps::Camera`* (`Camera.hpp`/`Camera.cpp`): menține poziția, ținta, direcțiile ortonormale (`Front`, `Right`, `Up`) și unghiurile `yaw`/`pitch`, generând matricea `view` cu `glm::lookAt` [3].
- *`gps::Shader`* (`Shader.hpp`/`Shader.cpp`): citește, compilează și linkează perechi de shadere GLSL, păstrând locațiile uniformelor uzuale de textură și un dicționar `uniformLocations`.
- *`gps::Model3D`* (`Model3D.hpp`/`Model3D.cpp`): încarcă modele Wavefront OBJ prin `tinyobjloader` [5], încarcă și cache-uiește texturile `.png` cu `stb_image` [6] (separat sRGB vs. liniar) și deleagă desenarea către obiectele `gps::Mesh` conținute.
- *`gps::Mesh`* (`Mesh.hpp`/`Mesh.cpp`): stochează vertecșii (`gps::Vertex`), indicii, texturile (`gps::Texture`) și identificatorii OpenGL (`gps::Buffers`: `VAO`, `VBO`, `EBO`, `instanceVBO`), executând randarea standard (`glDrawElements`) sau instanțiată (`glDrawElementsInstanced`).

= Prezentarea interfeței grafice utilizator / manual de utilizare

Interfața grafică este construită cu *Dear ImGui* [4] și este organizată pe ecrane dedicate fazelor sesiunii, suprapuse peste randarea 3D:

1. *Meniul principal (`##GrandPrixMenu`)*: permite selectarea circuitului (Monza, Silverstone, Monaco), a pilotului din grila F1 2026 (`20` piloți), distanța cursei (`5`, `10`, `20` tururi sau distanță completă), pneurile de start, camera inițială, modul cutiei de viteze (`Automatic`/`Manual`), ambreiajul la start, asistența la boxe, nivelul de realism al avariilor și al limitelor de pistă, vremea și accesul la *Car Setup / Garage*, *Free Practice* sau *START GRAND PRIX* (cu selecția modului de calificări/grilă).

#figure(
  image("screenshots/menu_principal.png", width: 88%),
  caption: [Meniul principal — configurarea cursei, selecția circuitului și a pilotului.],
)

2. *Grila de start și HUD-ul de cursă*: pe grilă (`##GrandPrixHUD`), bara cu 15 LED-uri și zona verde indică fereastra optimă de turație la stingerea celor 5 lumini roșii. În cursă și în *Drive Mode* sunt afișate *Broadcast HUD* (harta circuitului și grafice de viteză/accelerație/frână pe ultimele `30 s`), *Powertrain Dash* (treaptă, RPM, combustibil, baterie ERS), bannerul *Team Radio*, promptul interactiv de strategie la boxe și *Live Timing / Leaderboard* (`J`).

#figure(
  image("screenshots/cursa_monza_straight.png", width: 88%),
  caption: [Startul cursei pe linia dreaptă la Monza — *Live Timing / Leaderboard*, *Track Map* și *Powertrain Dash*.],
)

#figure(
  image("screenshots/drive_chase_hud.png", width: 88%),
  caption: [*Drive Mode* în *Chase Camera* — prompt interactiv *Pit Crew* după avarierea aripii față.],
)

3. *Panoul de control live (`Race Control`, tasta `H`)*: oferă FPS/frame time, controlul vremii (*Weather Director / Forecast*), strategie de boxe, mixer *Audio*, *Team Radio*, *Driving assists* (`ABS`, `Traction Control`, `Dynamic Racing Line`), *Tire telemetry* (temperaturi suprafață/miez și stare aripă/podea/pneuri), declanșare manuală `VSC`/`Safety Car`/`Red Flag`, moduri de randare (`1`–`4`), iluminare, post-procesare și secțiunea *Animations & Camera* (inclusiv butonul *Instant Replay (`F4`)*).

#figure(
  image("screenshots/imgui_control_panel.png", width: 88%),
  caption: [Panoul de control *Race Control* (Dear ImGui) deschis peste sesiunea de cursă.],
)

4. *Pit Stop și Instant Replay*: la intrarea în garajul echipei este afișat progresul schimbului de pneuri/reparațiilor. La activarea *Instant Replay* (`F4` din sesiune sau butonul dedicat din meniul de pauză `Esc`, panoul `H` și ecranele de rezultate), bara `##InstantReplay` afișează camera TV curentă, pilotul, slider-ul de poziție (`0–12 s`), butoanele `Play/Pause`, `1x/0.5x` și `Return to session (Esc)`.

#figure(
  image("screenshots/pit_stop_monza.png", width: 88%),
  caption: [Pit Stop activ la *Box 1 Ferrari* — 4 mecanici animați și consolă LED.],
)

#figure(
  image("screenshots/monaco_cockpit_ploaie.png", width: 88%),
  caption: [Vedere *Cockpit* pe ploaie la Monaco — *Halo*, pneuri *Inter (Green)* și reflexii SSR.],
)

== Manual rapid de utilizare și controale

Pașii de utilizare ai aplicației:
1. Lansează executabilul din pachetul extras sau din build-ul local (`./opengl_app` / `build-cmake/opengl_app`).
2. Alege circuitul, pilotul și opțiunile de realism din meniu; opțional ajustează setările în *Car Setup / Garage*.
3. Pornește *Free Practice* pentru explorare/testare sau *START GRAND PRIX* pentru calificări și cursă.
4. Folosește `C` pentru control manual, `V` pentru schimbarea camerei, `H` pentru panoul de control și `F4` (sau `Fn+F4` pe laptopuri cu taste multimedia, respectiv butonul din `Esc`/`H`) pentru *Instant Replay*.

#table(
  columns: (auto, auto, 1fr),
  table.header([Tastă / Control], [Context], [Acțiune]),
  [`W A S D` + `Mouse`], [Free Cam], [Deplasare și orientare cameră (`Shift` = viteză `3x`)],
  [`W` / `S` / `A` / `D`], [Drive Mode], [Accelerație / frână-marșarier / direcție (`Shift` = frână de mână)],
  [`Left Ctrl`], [Grilă (Manual)], [Ambreiaj la start — eliberare la stingerea celor 5 lumini roșii],
  [`Up` / `Down`], [Drive (Manual)], [Schimbare treaptă de viteză în sus / jos],
  [`Q` / `Left Alt` / `M`], [Drive Mode], [Comutare *DRS* / *ERS Boost* / limitator `80 km/h` pe Pit Lane],
  [`C` / `V` / `P`], [Sesiune], [Drive Mode / ciclare *Chase -> Cockpit -> T-Cam -> Free* / Presentation Tour],
  [`←` / `→`], [Cockpit / T-Cam / Replay], [Privire laterală stânga/dreapta; în Instant Replay sare `±2 s`],
  [`B` / `R`], [Practice / Calificări], [Schimbă monopostul focalizat / resetează mașina pe pistă],
  [`U` / `Y` / `6`], [Sesiune], [Ciclează pneul următor / *Box This Lap* (sau Accept `Y` / Refuse `6` sugestie)],
  [`E` / `G` / `F3`], [Practice / Avarie], [Pit Stop în boxe / trimite în Pit Box / Fast-Forward `8x` spre boxe],
  [`F4` / `Space`], [Sesiune / Replay], [Pornește-oprește *Instant Replay* / pauză-reluare (mașini sau replay)],
  [`J` / `I` / `N` / `H`], [Sesiune], [_Live Timing_ / raport _Team Radio_ / mute audio / panou _Race Control_],
  [`1` `2` `3` `4`], [Oricare], [Mod randare: `Solid` / `Wireframe` / `Point` / `Flat-Smooth shading`],
  [`K` / `L` / `F` / `O` / `T`], [Oricare], [Reflectoare / far spot / ceață / Bloom / ciclare oră cer (`0.5h..18.3h`)],
  [`F2` / `Esc`], [Oricare], [Revenire la meniul principal / meniu de pauză sau ieșire],
)

= Concluzii și dezvoltări ulterioare

Aplicația demonstrează integrarea unui simulator 3D multi-circuit în OpenGL 4.1 Core [1] cu 20 de monoposturi, fizică la pas fix `120 Hz`, strategie de boxe, Race Control, audio sintetizat și post-procesare HDR în timp real, păstrând portabilitatea pe Linux, Windows și macOS.

*Limite reale ale implementării actuale*:
- Nu există iluminare globală (*Global Illumination*) sau ocluzie ambientală (*SSAO*); iluminarea indirectă este aproximată printr-un termen ambiental uniform.
- Umbrele dinamice (`shadowMap`) sunt calculate exclusiv pentru lumina direcțională (soare/lună); reflectoarele și luminile de pistă nu proiectează umbre, iar razele volumetrice folosesc doar harta de umbre a luminii direcționale.
- Asset-urile statice ale circuitelor (inclusiv Monza, Silverstone și Monaco [9, 10, 11]) sunt generate offline prin scripturi Python [12, 13, 14] și încărcate ca fișiere `.obj`/`.png`.
- Materialele folosesc doar texturi difuze și speculare, fără *normal maps*; efectul *parallax* din `shaders/scene.frag` utilizează canalul roșu al hărții speculare ca pseudo-înălțime într-un singur pas.
- Modulul *Instant Replay* stochează în memorie starea completă a tuturor celor 20 de mașini la `30 Hz` (`361` cadre pentru `12 s`), limitând durata reluării la un interval scurt.

*Direcții viitoare de dezvoltare*:
- Trecerea la materiale PBR cu *normal maps*, *roughness* și *metallic* dedicate pentru asfalt, carbon și vopseaua monoposturilor.
- Adăugarea unui pas de *Screen-Space Ambient Occlusion (SSAO)* și a umbrelor pentru sursele principale din zona boxelor.
- Introducerea nivelurilor de detaliu (*LOD*) pentru spectatori, vegetație și clădiri pe circuitele urbane dense.
- Extinderea catalogului cu circuite suplimentare din setul *f1-circuits* [9].
- Compresia cadrelor de *Instant Replay* (stocarea doar a pozițiilor/unghiurilor și stărilor esențiale în locul întregii structuri `CarState`) pentru reluări de câteva minute.
- Extinderea suitei de teste automate pentru validarea suplimentară a scenariilor de cursă și a regresiei grafice.

= Referințe

1. Khronos Group, _The OpenGL Graphics System: A Specification (Version 4.1 Core Profile)_, 2010, #link("https://registry.khronos.org/OpenGL/specs/gl/glspec41.core.pdf")[registry.khronos.org/OpenGL/specs/gl/glspec41.core.pdf].
2. GLFW Contributors, _GLFW Documentation (v3.4)_, 2024, #link("https://www.glfw.org/documentation.html")[glfw.org/documentation.html].
3. G-Truc Creation, _OpenGL Mathematics (GLM)_, #link("https://github.com/g-truc/glm")[github.com/g-truc/glm].
4. Omar Cornut, _Dear ImGui: Bloat-free Graphical User Interface for C++ (v1.93.2 WIP)_, #link("https://github.com/ocornut/imgui")[github.com/ocornut/imgui].
5. Syoyo Fujita, _tinyobjloader (v1.0.2, MIT License)_, 2012–2016, #link("https://github.com/tinyobjloader/tinyobjloader")[github.com/tinyobjloader/tinyobjloader].
6. Sean Barrett, _stb_image: public domain image loader (v2.26)_, #link("https://github.com/nothings/stb")[github.com/nothings/stb].
7. David Reid, _miniaudio: Audio playback and capture library (v0.11.23)_, 2025, #link("https://miniaud.io/docs")[miniaud.io/docs].
8. Niels Lohmann, _JSON for Modern C++ (`nlohmann/json` v3.11.2, MIT License)_, 2013–2022, #link("https://github.com/nlohmann/json")[github.com/nlohmann/json].
9. Tomislav Bacinger, _f1-circuits — Monza (`it-1922.geojson`)_, MIT License, 2019–2025, #link("https://github.com/bacinger/f1-circuits/blob/master/circuits/it-1922.geojson")[github.com/bacinger/f1-circuits/.../it-1922.geojson].
10. Tomislav Bacinger, _f1-circuits — Silverstone (`gb-1948.geojson`)_, MIT License, 2019–2025, #link("https://github.com/bacinger/f1-circuits/blob/master/circuits/gb-1948.geojson")[github.com/bacinger/f1-circuits/.../gb-1948.geojson].
11. Tomislav Bacinger, _f1-circuits — Monaco (`mc-1929.geojson`)_, MIT License, 2019–2025, #link("https://github.com/bacinger/f1-circuits/blob/master/circuits/mc-1929.geojson")[github.com/bacinger/f1-circuits/.../mc-1929.geojson].
12. Python Software Foundation, _Python 3 Documentation_, #link("https://docs.python.org/3/")[docs.python.org/3/].
13. NumPy Developers, _NumPy Documentation_, #link("https://numpy.org/doc/")[numpy.org/doc/].
14. Jeffrey A. Clark & Pillow Contributors, _Pillow (PIL Fork) Documentation_, #link("https://pillow.readthedocs.io/")[pillow.readthedocs.io/].
15. Typst GmbH, _Typst Documentation_, #link("https://typst.app/docs/")[typst.app/docs/].
16. Milan Ikits & Marcelo Magallon, _GLEW: The OpenGL Extension Wrangler Library (v2.2.0)_, #link("https://glew.sourceforge.net/")[glew.sourceforge.net/].

#heading(numbering: none, outlined: false)[Anexă: Compilare, distribuție și verificare]

Proiectul se compilează cross-platform cu *CMake* (`CMakeLists.txt`), existând și `Makefile` pentru Linux. În `main.cpp`, `locateResources()` detectează automat directorul activelor (`tracks/circuits.json`) relativ la executabil pe Windows, macOS (`.app/Contents/Resources`) și Linux, susținând pachetele standalone (`Simulator-Windows-x64.zip`, `Simulator-macOS-Universal.zip`, `Simulator-Linux-x86_64.tar.gz`). Documentația este editată în *Typst* [15] (`docs/documentatie-proiect.typ`).

```bash
cmake -S . -B build-cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-cmake -j
ctest --test-dir build-cmake --output-on-failure
```

La rularea `ctest --test-dir build-cmake --output-on-failure` din această sesiune, toate cele *10 suite de teste automate* au trecut fără erori: `game_tests`, `race_control_tests`, `ai_strategy_tests`, `damage_tests`, `powertrain_tests`, `setup_tests`, `replay_tests`, `race_experience_tests`, `silverstone_race` și `monaco_race`.
