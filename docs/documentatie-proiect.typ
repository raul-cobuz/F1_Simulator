#import "doc-template.typ": doc-layout, note-box

#show: doc-layout.with(
  title: "Simulator 3D Formula 1 Multi-Circuit",
  subtitle: "Documentație tehnică a aplicației OpenGL 4.1 — circuite, fizică, sisteme de cursă, Instant Replay și pipeline grafic",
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

#outline(title: "Cuprins", indent: 1.4em, depth: 2)
#v(0.8em)

= Prezentarea temei și arhitectura generală

Proiectul implementează un simulator 3D interactiv de Formula 1 scris în *C++17* peste *OpenGL 4.1 Core Profile*, conceput să ruleze nativ pe *Linux*, *Windows* și *macOS*. Aplicația simulează o grilă completă de *20 de monoposturi* grupate în *10 echipe* (`CAR_COUNT = 20`, `TEAM_COUNT = 10`, sezonul 2026) pe trei circuite reale: *Autodromo Nazionale Monza*, *Silverstone Circuit* și *Circuit de Monaco*.

Alegerea profilului *OpenGL 4.1 Core* (`Window.cpp`) asigură compatibilitatea cu macOS (unde 4.1 este versiunea maximă suportată nativ), motiv pentru care aplicația evită compute shaderele și SSBO-urile din OpenGL 4.3. În schimb, iluminarea *Forward+* folosește *Texture Buffer Objects* (`GL_TEXTURE_BUFFER`), iar selecția arborilor instanțiați rulează pe CPU cu testare de frustum și desenare prin `glDrawElementsInstanced`.

Codul sursă a fost separat din fostul fișier monolitic într-o bibliotecă statică modulară (`game_core` în `CMakeLists.txt`), orchestrată de bucla cu pas fix din `main.cpp`.

#figure(
  image("screenshots/menu_principal.png", width: 88%),
  caption: [Meniul principal al simulatorului — selecția circuitului, a pilotului din grila 2026 și a parametrilor de realism.],
)

= Circuitele și generarea scenei 3D

== Catalogul de circuite

Circuitele sunt declarate în `tracks/circuits.json` și încărcate dinamic prin `selectCircuit()` (`Assets.cpp`) și `loadSceneCoords()` (`Track.cpp`). Datele de contur provin din coordonate geografice longitudine/latitudine (`tracks/*_lonlat.json`, sursă `f1-circuits`), convertite în coordonate OpenGL de scripturile Python `generate_f1_scene.py`, `generate_extra_assets.py`, `generate_circuit.py` și `generate_monaco.py`.

#table(
  columns: (auto, auto, auto, auto, 1fr),
  table.header([Circuit], [Eveniment], [Lungime], [Tururi], [Particularități în scenă]),
  [*Monza*], [`ITALIAN GRAND PRIX`], [`5 793 m`], [`53`], [Șicanele Rettifilo, Roggia și Ascari, Lesmo 1 & 2, pădure de pini instanțiată (`pineForest: true`), panouri 150/100/50 m, pasaj istoric.],
  [*Silverstone*], [`BRITISH GRAND PRIX`], [`5 891 m`], [`52`], [Secțiunea Maggotts–Becketts–Chapel, zonă DRS pe Hangar Straight (`0.18 -> 0.202 -> 0.298`).],
  [*Monaco*], [`MONACO GRAND PRIX`], [`3 337 m`], [`78`], [Traseu stradal îngust (`10.4 m`), elevație 3D (`hasElevation`), zonă `riviera`, palmieri și *tunel iluminat* (`tunnel_lights`, `tv_tunnel`).],
)

== Reprezentarea traseului prin spline Catmull-Rom

`buildPath()` (`Track.cpp`) construiește traseul continuu închis prin interpolare *Catmull-Rom* între punctele `waypoints_gl` din `scene_coords.json`, precalculând lungimea cumulată a arcului (`splineArc`) și vectorii tangenți (`splineTangents`). Dacă punctele conțin diferențe de înălțime pe axa Y peste pragul de `0.25 m`, se activează `hasElevation` (cazul *Circuit de Monaco*), astfel încât mașinile, camerele și umbrele urmăresc panta reală a drumului.

Funcția `trackSurfaceAt()` determină suprafața de sub fiecare roată (`TrackSurface::Asphalt`, `Kerb`, `OffTrack`) în funcție de distanța laterală față de axul pistei (`trackHalfWidth`, implicit `7.0 m`, `5.2 m` la Monaco) și lățimea vibratoarelor (`KERB_WIDTH = 1.5 m`).

#figure(
  image("screenshots/monaco_zi.png", width: 88%),
  caption: [Circuit de Monaco — traversarea tunelului iluminat, cu reflexii SSR pe asfalt și tabela _Live Timing_.],
)

== Obiectele scenei și separarea coliziunilor

Fiecare scenă reunește elemente comune și elemente locale circuitului:
- *Pista, vibratoarele și barierele* (`track.obj`, `curbs.obj`, `barriers.obj`): barierele lasă o deschidere controlată în zona liniei boxelor și generează segmente `Aabb` în `scene_coords.json`.
- *Portalul de start/sosire* (`start_bridge.obj`): separat geometric între grinda superioară (`start_bridge`, `Y >= 8.0 m`) și cei doi stâlpi laterali (`start_bridge_pillars`), astfel încât `resolveStaticCollisions()` să ignore cutiile suspendate (`box.min.y > 1.8f`) și să lase asfaltul complet liber.
- *Clădirea boxelor și cele 10 stații Pit Box* (`pit_building.obj`, `pit_box.obj`, `pit_mechanic.obj`): câte un garaj dedicat fiecărei echipe din cele 10 (`pitStations[0..9]`), echipat cu marcaje pe asfalt, consolă LED dinamică și *4 mecanici animați*.
- *Tribune și spectatori* (`grandstand.obj`, `crowd.obj`, `cornerCrowds`): spectatorii sunt grupați într-un singur mesh cu atlas `crowd.png` (8 scheme de culori) și oscilație colectivă în `Rendering.cpp`.
- *Monoposturile și componentele detașabile*: fiecare dintre cele 20 de mașini folosește un șasiu (`carBodies`), aripă față separată (`carFrontWings`, ascunsă la avarie totală `frontWingDamage >= 1.0`), cască de pilot (`carHelmets`, ascunsă în _Cockpit_ pentru a nu obtura camera), clapetă DRS mobilă (`carDrsFlaps`) și 4 roți independente (`wheel_fl/fr/rl/rr.obj`) colorate dinamic după compoziția pneului.

#note-box(title: "Notă de verificare — regenerarea asset-urilor")[
  Documentația păstrează din fișierele Python (`generate_f1_scene.py`, `generate_extra_assets.py`, `generate_monaco.py`) că asset-urile `.obj`/`.png` pot fi regenerate prin Python + NumPy + Pillow (sau Blender `bpy`). Executarea scripturilor de regenerare nu a fost rulată în această sesiune; verificarea s-a făcut pe fișierele existente din `models/`.
]

= Camerele și navigarea vizuală

Sistemul de camere din `App.cpp` acoperă cinci moduri distincte, plus camera orbitală din meniu și camerele TV automate din *Instant Replay*:

1. *Free Cam* (`FollowView::Free`): navigare liberă cu `W A S D` și orientare din mouse (`Shift` pentru viteză `3x`), cu detecția coliziunilor `cameraBlocked()` împotriva cutiilor `Aabb` și limitelor scenei.
2. *Chase Camera* (`FollowView::Chase`): urmărire în spatele monopostului focalizat prin interpolare exponențială (`updateChaseCamera()`), cu factor de amortizare adaptat lățimii pistei (`12.0` pe circuite stradale înguste, `6.0` pe circuite late).
3. *Cockpit Camera* (`FollowView::Cockpit`): poziționată la nivelul căștii pilotului (`(-0.06, 0.76, 0.0)` în spațiul șasiului), înclinată la `-4°` și cu câmp vizual dedicat (`fov = 58°`). Include mișcare dinamică a capului (`HeadMotion`) la accelerație, frânare, viraj, vibrații de motor pe grilă și privire laterală la `←` / `→` (`±48°`).
4. *T-Cam* (`FollowView::TCam`): montată pe airbox deasupra sistemului Halo (`(-0.40, 1.115, 0.0)`), orientată la `-10°` cu aceleași efecte de vibrație și privire laterală.
5. *Presentation Tour* (`P`, `toggleCameraTour()`): tur orbital automat de-a lungul spline-ului circuitului la înălțime ridicată (disponibil în afara cursei propriu-zise).

În `Menu`, `Garage` și `RaceSetup`, camera orbitează lin în jurul monopostului selectat (`menuOrbitAngle`). Ciclarea camerelor pe parcursul sesiunii se face cu tasta `V`: în mod normal parcurge `Chase -> Cockpit -> T-Cam -> Free`, iar în *Drive Mode* revine direct din `T-Cam` în `Chase` (inclusiv pe grila de start).

#figure(
  image("screenshots/monaco_cockpit_ploaie.png", width: 88%),
  caption: [Vedere _Cockpit_ pe circuitul Monaco în condiții de ploaie — sistemul Halo, pneuri _Inter (Green)_ și reflexii pe asfalt.],
)

= Fizica vehiculului, pneurile și avariile

== Bucla la 120 Hz și modelul de propulsie

Simularea rulează cu pas fix `FIXED_DT = 1.0 / 120.0 s` în `main.cpp` (cu opțiune de _Fast-Forward 8x_ la boxe pe `F3`, maxim `24` pași pe cadru). Între pași, `interpolateCarRenderState()` interpolează poziția, unghiul `yaw`, ruliul, tangajul, bracajul, rotația roților și unghiul clapetei DRS din `CarSnapshot`.

`CarPhysics.cpp` modelează un grup motopropulsor F1 în *8 trepte* (`GEAR_COUNT = 8`):
- *Turații*: ralanti la `3 800 RPM`, schimbare automată la `11 500 RPM`, limitator la `12 200 RPM` și întrerupere de cuplu la schimbarea treptei (`SHIFT_CUT_DURATION = 0.055 s`).
- *Etajare*: vitezele la `redline` cresc de la `28.0 m/s` în treapta 1 până la `101.5 m/s` (`~365 km/h`) în treapta 8 (`GEAR_REDLINE_SPEED`), putând fi comutată cutia `Automatic` sau `Manual (Up/Down)`.
- *Masă dinamică și combustibil*: masa uscată este `798.0 kg`, la care se adaugă până la `110.0 kg` combustibil (`1.98 kg/tur` în cursă, `5.0 kg` în calificări, `25.0 kg` în Free Practice), influențând accelerația și ritmul.
- *DRS și ERS*: deschiderea DRS (`Q`, eligibilă sub `1 s` la linia de detecție și la umezeală `< 10%`) reduce rezistența aerodinamică cu `20%` (`DRS_DRAG_FACTOR = 0.80f`). Sistemul ERS (`Left Alt`) adaugă `6.5 m/s²` la accelerație consumând bateria (`0.12/s`) și recuperează energie la frânare.

== Pneuri, model termic și setări de garaj

Cele *5 compoziții de pneuri* (`TIRE_COMPOUNDS` în `GameTypes.hpp`) au curbe de aderență interpolate pentru `0%`, `10%`, `35%`, `60%` și `100%` apă pe pistă, distanțe nominale de uzură și ferestre termice proprii:

#table(
  columns: (auto, auto, auto, auto, auto),
  table.header([Compoziție], [Aderență uscat], [Aderență 100% ud], [Distanță nominală], [Fereastră termică optimă]),
  [*Soft (Red)*], [`1.10`], [`0.13`], [`39 000 m`], [`78 – 96 °C`],
  [*Medium (Yellow)*], [`1.00`], [`0.12`], [`60 000 m`], [`84 – 104 °C`],
  [*Hard (White)*], [`0.93`], [`0.11`], [`93 000 m`], [`92 – 116 °C`],
  [*Inter (Green)*], [`0.80` (`0.99` la `35%`)], [`0.40`], [`60 000 m`], [`57 – 79 °C`],
  [*Wet (Blue)*], [`0.65` (`0.89` la `60%`)], [`0.86`], [`66 000 m`], [`45 – 66 °C`],
)

Pentru fiecare dintre cele 4 roți (`TireState`), `updateTires()` urmărește separat temperatura de suprafață (`surfaceTemp`), temperatura miezului (`coreTemp`), uzura (`wear`), _graining_-ul, _blistering_-ul, murdărirea la ieșirea în decor (`dirt`) și eventuala pană (`carcassDamage = 1.0`).

În *Car Setup / Garage* (`GarageSetup`), utilizatorul poate regla aripile față/spate (`1–50`), distribuția frânelor (`50–66%`), presiunile (`frontTyrePsi`, `rearTyrePsi`), rigiditatea suspensiei (`1–10`) și diferențialul (`50–100%`), sau poate selecta unul dintre cele trei preseturi (`Balanced`, `MonzaLowDrag`, `HighDownforce`). În `Drive Mode`, sunt disponibile asisturile *ABS*, *Traction Control* (`Off`, `Medium`, `Full`) și *Dynamic Racing Line* (desenată cu `racing_line.vert/.frag` în verde/galben/roșu după viteza și aderența curentă).

== Coliziuni și avarii

`resolveStaticCollisions()` și `resolveCarCollisions()` testează trei puncte pe axa șasiului față de cutiile `Aabb` ale barierelor și față de ceilalți concurenți. În funcție de nivelul ales (`DamageMode`: `Off`, `Low`, `Medium`, `UltraRealistic`), viteza și zona impactului produc:
- *Avarie la aripa față* (`frontWingDamage`): la impact frontal sever, aripa se desprinde vizual și adaugă `4.0 s` pentru înlocuire la următorul Pit Stop.
- *Avarie la podea* (`floorDamage`): reduce forța de apăsare la viteză mare și crește rezistența aerodinamică până la finalul sesiunii.
- *Pană la roată* (`carcassDamage`): reduce drastic aderența și viteza, determinând mașina să ruleze încet până la boxe pentru schimb de pneuri.

= Sistemele de cursă, AI și strategia de Pit Stop

== Calificări, startul de pe grilă și sesiuni

`Session.cpp` gestionează întregul flux de sesiune (`SessionPhase`):
- *Free Practice*: explorare liberă cu comutare între mașini (`B`), intrare/ieșire din `Drive Mode` (`C`), resetare pe pistă (`R`) și shortcut-uri de boxe (`E`/`G`).
- *Basic Grid Order*: start direct de pe grila P1–P20.
- *One-Shot Qualifying*: un tur lansat pe pistă liberă; ceilalți 19 piloți sunt simulați ca _ghost cars_ translucide (`alpha = 0.30`) fără coliziune.
- *Knockout Qualifying (Q1 / Q2 / Q3)*: trei etape eliminatorii a câte un tur lansat (`20 -> 15 -> Top 10`), stabilind grila finală pentru cursă.

Pe grilă (`SessionPhase::Grid`), cele 5 lumini roșii se aprind succesiv și se sting după o pauză aleatorie. Pilotul dozează accelerația `W` în zona optimă (`9 375 – 11 015 RPM`, dulce la `~10 200 RPM`); în modul *Manual Clutch*, eliberarea tastei `Left Ctrl` înainte de stingerea luminilor aplică o penalizare de `+5 s` pentru _Jump Start_.

#figure(
  image("screenshots/grand_prix_grid.png", width: 88%),
  caption: [Procedura de start pe grila Monza — semafor cu 5 lumini, bară RPM și mesaj _Team Radio_.],
)

== AI Racecraft și strategie de cursă

`Race.cpp` controlează adversarii autonomi folosind un _lookahead_ pe curbură în mai multe puncte, efect de aspirație (_slipstream_), depășiri pe culoare libere, apărare de poziție și erori ocazionale la aderență scăzută sau uzură mare.

În `PitStop.cpp`, funcția `decideAiStop()` evaluează la intrarea pe linia boxelor oportunitatea unui *undercut* (oprire anticipată dacă rivalul din față are pneuri uzate și reintrarea este liberă), a unui *overcut* (extindere cu un tur când rivalul oprește primul), precum și schimbările obligatorii la ploaie sau avarii. Pentru jucător, `updatePlayerPitStrategy()` generează carduri interactive de strategie (`Accept [Y]` / `Refuse [6]`).

== Pit Stop animat și Race Control

Fiecare echipă are un garaj propriu (`pitStations[0..9]`). Oprirea în zona boxei proprii declanșează `updateCarPitStop()` (`2.8 s` nominal, plus `+4.0 s` dacă se schimbă aripa față și `+5.0 s` dacă există penalizare de executat înaintea schimbului). Cei 4 mecanici se deplasează și își animează pistoalele pneumatice prin `computePitMechanicTransforms()`, iar semaforul consolei își schimbă culoarea emisivă prin `currentPitSignalColor()`.

#figure(
  image("screenshots/pit_stop_monza.png", width: 88%),
  caption: [Pit Stop activ la _Box 1 Ferrari_ — 4 mecanici animați, consolă LED și cronometru de service.],
)

`RaceControl.cpp` supraveghează incidentele și regulile:
- *Steag galben pe sector* (`SECTOR_END_T`, 3 sectoare): interzice depășirile și închide DRS.
- *Virtual Safety Car (`VSC`)* și *Safety Car (`SafetyCar`)*: declanșate automat la mașini oprite sau incidente persistente (ori manual din panoul _Race Control_). Sub `SafetyCar`, mașina de siguranță (`paceCarAsset`) rulează fizic pe circuit, iar intrarea la boxe se închide în primele 10 secunde.
- *Steag Roșu (`Red`)*: la blocaje prelungite, cursa se suspendă și se reia după 8 secunde prin restart de pe grilă, păstrând ordinea, uzura pneurilor și penalizările.
- *Steaguri albastre (`blue`)*: avertizează piloții întârziați când un lider se apropie la sub `80 m`.
- *Penalizări (`+5 s`, `RacePenalty`)*: _YellowPass_, _PitSpeeding_ (peste `80 km/h` pe Pit Lane, limitator pe `M`), _JumpStart_, _TrackLimits_ (3 ieșiri cu toate 4 roțile în modul `UltraRealistic`) și _ClosedPit_.

= Instant Replay

Modulul *Instant Replay* (`Replay.hpp`, `Replay.cpp`), integrat în `main.cpp`, `App.cpp`, `Rendering.cpp`, `PitStop.cpp` și `UI.cpp`, permite revederea ultimelor *12 secunde* de acțiune din orice sesiune activă sau încheiată (`F4` sau butonul _Instant Replay_ din meniul de pauză / rezultate).

== Înregistrare circulară și reconstrucție a scenei

La fiecare 4 pași de fizică (`ticksPerSample = 4`, adică un eșantion la `1/30 s` și maxim `samplesInClip = 361` cadre în coada `std::deque<Frame> history`), `Replay::recordTick()` salvează:
- *Starea globală a scenei (`Replay::Scene`)*: faza sesiunii, intensitatea ploii, umezeala pistei, ora cerului (`skyHour`), starea luminilor de start, poziția și vizibilitatea Safety Car-ului și ceasul cursei.
- *Starea completă a celor 20 de monoposturi*: poziții, viteze, RPM, avarii la aripa față, compoziția pneurilor, progresul Pit Stop-ului și starea de abandon.

În timpul redării (`Replay::active() == true`), `buildPlaybackCars()` interpolează între două cadre consecutive din istoric folosind aceeași funcție `interpolateCarRenderState()` ca randarea live, cu _angle unwrapping_ pentru rotația roților (`wheelSpin`) și protecție la repoziționări bruște (`> 15 m`, de ex. teleportare sau resetare pe pistă). Starea live a sesiunii și camera utilizatorului sunt salvate înainte de pornire și restaurate integral la apăsarea `Esc` sau `F4` (`Replay::stop()`).

== Camere TV automate și detecție de tunel

La pornirea reluării, `buildCameras()` generează o rețea de camere fixe pe marginea circuitului la fiecare `~60 m` (alternând stânga/dreapta pistei). Pentru porțiunile acoperite (tunelul din Monaco delimitat de fracțiunile `coords.tvTunnel` din `scene_coords.json`), camerele sunt coborâte sub plafon (`y = +3.2 m`, `offset = trackHalfWidth - 1.1 m`) și `sample()` aplică o penalizare de cost (`+140.0`) pentru a evita comutarea prin peretele tunelului.

Alegerea camerei optime verifică și eventualele obstrucționări cu `shotObstructed()` (test rază–AABB față de `colliders`), aplică histerezis de `-10.0` pe camera curentă pentru a preveni alternanța rapidă la granița dintre camere și ajustează dinamic câmpul vizual între `25°` și `55°` în funcție de distanța până la monopostul urmărit.

#note-box(title: "Controale Instant Replay (UI & tastatură)")[
  Interfața `renderReplayHud()` afișează numărul camerei TV (`TV 01..`), pilotul urmărit și bara de derulare temporală (`0.0 – 12.0 s`). Redarea suportă pauză/reluare (`Space`), salturi de `±2 s` (`←` / `→`), viteză normală sau slow-motion (`1x` / `0.5x`), efect audio Doppler/proximitate în `updateRaceAudio()` și revenire instantanee la sesiune (`Esc` sau `F4`).
]

= Pipeline-ul grafic, vremea, audio și interfața

== Pipeline-ul de randare în OpenGL 4.1 (`Rendering.cpp`)

Fiecare cadru execută în `renderScene()` următoarele etape:
1. *TAA Jitter & Cer procedural*: decalaj sub-pixel Halton în 8 pași aplicat proiecției și actualizarea poziției soarelui/lunii (`updateSky()`).
2. *Shadow Pass (`renderShadowPass()`)*: randare într-o hartă de adâncime `2048×2048` (`GL_DEPTH_COMPONENT24`) folosind `shaders/depth.vert/.frag`, cu `glCullFace(GL_FRONT)` și `glPolygonOffset` pentru obiectele solide (respectiv fără culling pentru `billboards`, `trees`, `crowd`).
3. *Selecție pini & Forward+ Light Clustering*: `cullPines()` filtrează pe CPU instanțele de pini împotriva celor 6 plane ale frustumului; `updateLighting()` clasifică până la `137` surse punctiforme (`6` reflectoare, `120` lumini de pistă, `10` semafoare Pit Box, `1` beacon de start) într-o grilă de `16×10` tile-uri (`MAX_TILE_LIGHTS = 32`) și le încarcă în 4 *Texture Buffer Objects* (`GL_RGBA32F` / `GL_R32I`).
4. *Pasul principal HDR (`hdrFBO`)*: `shaders/scene.vert/.frag` calculează iluminarea Blinn-Phong cu umbrire *PCF 3×3*, luminile punctiforme din tile, spotul mașinii, _parallax mapping_ opțional pe suprafețele pistei și emisivitate HDR (stop ploaie/ERS pulsatoriu, LED-uri boxe, lumini tunel), scriind în `hdrColorTex` (`GL_RGBA16F`), `hdrBrightTex` (`GL_RGBA16F`) și `hdrVelocityTex` (`GL_RG16F` — viteza per-pixel pentru TAA și motion blur).
5. *Elemente transparente și atmosferă*: _ghost cars_ (`alpha = 0.30`), `renderSkybox()` (`skybox.frag`), _Dynamic Racing Line_, `2 000` de segmente de ploaie (`rain.vert/.frag`) și până la `3 000` particule de stropi/spray (`particles.vert/.frag`).
6. *Post-procesare (`postProcess()`)*: *SSR* (`ssr.frag`) pe asfaltul umed modulat de `trackWetness`, *TAA* (`taa.frag`), *Volumetric Light Shafts* (`volumetric.frag`), *Bloom* ping-pong (`blur.frag`) și compunere finală (`postprocess.frag`) cu *Motion Blur* pe 8 eșantioane, tone mapping *ACES Filmic* și corecție gamma `1/2.2`.

#figure(
  image("screenshots/wireframe_mode.png", width: 88%),
  caption: [Modul de randare _Wireframe_ (`GL_LINE`, tasta `2`) pe circuitul Monaco — geometria pistei, a palmierilor și a clădirilor.],
)

== Weather Director, Audio (`miniaudio`) și Team Radio

`WeatherDirector.hpp` rulează ciclul meteo (`Clear`, `Drizzle`, `Heavy`, `Drying`), calculează rata de umezire/uscare a asfaltului și generează prognoza pe următoarele 3 minute (`6` ferestre a câte `30 s`).

`RaceAudio.cpp` sintetizează în timp real prin *miniaudio* sunetul motorului (dependent de `RPM` și treaptă), derapajul pneurilor, ploaia, pistolul pneumatic din boxe, efectul Doppler pentru camerele externe/replay, tonurile semaforului de start și semnalele *Team Radio*. `TeamRadio.cpp` gestionează coada de transmisii cu _cooldown_ pe subiecte (`RadioTopic`), istoric de 8 mesaje, raport rapid pe tasta `I` și sinteză vocală opțională pe Linux (`espeak-ng` / `spd-say`).

== Interfața grafică Dear ImGui (`UI.cpp`)

Interfața îmbină ecrane de configurare, elemente HUD de cursă și un panou de control live:
- *HUD de cursă*: _Broadcast HUD_ cu steaguri/penalizări/DRS/ERS, _Live Timing / Leaderboard_ (`J`) cu 20 de piloți și timpi pe 3 sectoare, _Track Map_ cu grafice de viteză/accelerație/frână pe ultimele `30 s`, _Powertrain Dash_ (treaptă, RPM, combustibil, ERS) și bannerul _Team Radio_.
- *Panoul `Race Control` (`H`)*: oferă acces live la _Weather Director_, strategie de boxe, mixer _Audio_, _Team Radio_, _Driving assists_, _Tire telemetry_ (temperaturi și avarii per componentă), declanșare manuală `VSC`/`Safety Car`/`Red Flag`, moduri de randare (`1`/`2`/`3`/`4`), iluminare și parametri de post-procesare.

#figure(
  image("screenshots/imgui_control_panel.png", width: 88%),
  caption: [Panoul de control _Race Control_ (Dear ImGui) și HUD-ul de cursă cu telemetrie și _Team Radio_.],
)

#figure(
  image("screenshots/cursa_monza_straight.png", width: 88%),
  caption: [Startul cursei pe linia dreaptă la Monza — _Live Timing / Leaderboard_, _Track Map_ și _Powertrain Dash_.],
)

#figure(
  image("screenshots/drive_chase_hud.png", width: 88%),
  caption: [_Drive Mode_ în _Chase Camera_ — prompt interactiv de strategie la boxe (_Pit Crew_) după avarierea aripii față.],
)

= Structuri de date, module și controale rapide

== Organizarea modulelor

```text
main.cpp              — Buclă 120 Hz, locateResources(), dispatch UI/Replay
 ├── App.hpp/cpp      — Fereastră, input, camere, cadru audio
 ├── Session.hpp/cpp  — Meniu, calificări One-Shot/Q1-Q3, start, clasament
 ├── Track.hpp/cpp    — Circuite JSON, Catmull-Rom, DRS și tv_tunnel
 ├── CarPhysics.*     — Fizică 120 Hz, 8 trepte, pneuri, avarii, setup
 ├── Race.hpp/cpp     — AI racecraft, reguli DRS/ERS, timing pe sectoare
 ├── PitStop.hpp/cpp  — 10 garaje, 4 mecanici animați, strategie AI/player
 ├── RaceControl.*    — Steaguri galbene, VSC, Safety Car, Red Flag, +5s
 ├── Replay.hpp/cpp   — Instant Replay (buffer 12 s, camere TV, 0.5x/1x)
 ├── WeatherDirector  — Faze meteo, umezire/uscare, prognoză 6 × 30 s
 ├── RaceAudio.*      — Sinteză miniaudio și mixer multi-canal
 ├── TeamRadio.*      — Coadă transmisii, istoric și TTS opțional Linux
 ├── Assets.hpp/cpp   — Încărcare dinamică modele 3D și livery-uri
 ├── Rendering.*      — Shadow 2048², Forward+ TBO, pine culling, HDR/ACES
 ├── UI.hpp/cpp       — Dear ImGui (Meniu, Garage, HUD, Race Control, Replay)
 └── gps::Window / Camera / Shader / Model3D / Mesh — Bază OpenGL 4.1
```

== Structuri de date principale

#block(breakable: false)[
#table(
  columns: (auto, auto, 1fr),
  table.header([Structură], [Fișier], [Rol și câmpuri esențiale]),
  [`CarState`], [`GameTypes.hpp`], [Starea completă a monopostului: `pose`, `renderPose`, `gear`, `rpm`, `fuelKg`, `tires[4]`, `timing`, `rules`, `setup`, `frontWingDamage`, `floorDamage`, stare Pit Stop și AI.],
  [`CarSnapshot`], [`GameTypes.hpp`], [Snapshot salvat la `120 Hz` pentru interpolare și _Instant Replay_ (`position`, `yaw`, `roll`, `pitch`, `steerAngle`, `wheelSpin`, `drsAngle`).],
  [`TireState` / `TireCompoundInfo`], [`GameTypes.hpp`], [Temperaturi `surfaceTemp` / `coreTemp`, `wear`, `carcassDamage`, `graining`, `blistering`, plus curbele de aderență pe uscat/ud.],
  [`GarageSetup`], [`GameTypes.hpp`], [Aripă față/spate, `brakeBias`, presiuni pneuri, rigiditate suspensie și blocaj diferențial.],
  [`RaceControl`], [`RaceControl.hpp`], [`ControlFlag` (`Green`, `VSC`, `SafetyCar`, `Returning`, `Red`), `vscDelta`, `infringements`, `blue`.],
  [`Replay::Frame` / `TvCamera`], [`Replay.cpp`], [Cadru capturat (`Scene` + `cars[20]`) și poziția camerelor TV de pe margine cu indicator `inTunnel`.],
  [`WeatherDirector`], [`WeatherDirector.hpp`], [Faza curentă, `rain`, `wetness` și `forecast()` pe 6 intervale de `30 s`.],
)
]

== Tabel de controale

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

= Compilare, distribuție și verificare automată

Proiectul se compilează cross-platform cu *CMake* (existând și `Makefile` pentru Linux). În `main.cpp`, funcția `locateResources()` detectează automat directorul activelor (`tracks/circuits.json`) relativ la executabil pe Windows, macOS (`.app/Contents/Resources`) și Linux, permițând distribuirea pachetelor standalone (`Simulator-Windows-x64.zip`, `Simulator-macOS-Universal.zip`, `Simulator-Linux-x86_64.tar.gz`).

```bash
cmake -S . -B build-cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-cmake -j
ctest --test-dir build-cmake --output-on-failure
```

La rularea `ctest --test-dir build-cmake --output-on-failure` efectuată după adăugarea modulului `Replay`, toate cele *10 suite de teste automate* au trecut fără erori: `game_tests`, `race_control_tests`, `ai_strategy_tests`, `damage_tests`, `powertrain_tests`, `setup_tests`, `replay_tests`, `race_experience_tests`, `silverstone_race` și `monaco_race`.

#note-box(title: "Verificare necesară din partea autorului")[
  - Confirmă dacă arhivele precompilate din rădăcină (`Simulator-*.zip`/`.tar.gz`) și varianta binară `build-cmake` includ ultima modificare `Replay` înainte de predare (în această sesiune s-a compilat `build-cmake` și s-au rulat cele 10 teste; regenerarea arhivelor de distribuție și rularea interactivă a executabilului după ultimul patch `Replay` nu au fost executate).
  - Confirmă dacă dorești păstrarea ambelor variante de documentație (`docs/documentatie-proiect.pdf` generat cu Typst și `DOCUMENTATIE_SPG.md` / `DOCUMENTATIE_SPG.pdf` din rădăcină).
]
