# Monza, Silverstone și Monaco — Simulator 3D OpenGL

## Rulare la predare

Extrage arhiva potrivită și pornește aplicația direct. Este necesar un driver video cu suport pentru OpenGL 4.1.

| Sistem | Arhivă | Aplicație |
|---|---|---|
| Windows 10 sau 11, x64 | [Simulator-Windows-x64.zip](Simulator-Windows-x64.zip) | `F1 Simulator/opengl_app.exe` |
| macOS 11+, Intel și Apple Silicon | [Simulator-macOS-Universal.zip](Simulator-macOS-Universal.zip) | `F1 Simulator.app` |
| Linux x86-64 | [Simulator-Linux-x86_64.tar.gz](Simulator-Linux-x86_64.tar.gz) | `Simulator/opengl_app` |

Pachetele Linux și Windows folosesc codul din `c6cfa1d`. [Rezultatele testelor de lansare](docs/release-c6cfa1d.md) includ configurațiile verificate și limitele testării. Pachetul macOS este dintr-o versiune anterioară.

Păstrează dosarul extras complet. Pachetul macOS are semnătură ad-hoc. Dacă Gatekeeper blochează prima deschidere, urmează pașii pentru aplicații nenotarizate. [Instrucțiuni Apple](https://support.apple.com/en-us/102445)


Alege circuitul din meniul **Circuit** înainte de Grand Prix sau Free Practice. Monza are 5,793 km și 53 de tururi pentru cursa completă, Silverstone are 5,891 km și 52 de tururi, iar Monaco are 3,337 km și 78 de tururi.

La [Monaco](tracks/monaco_preview.jpg), apasă **T** de două ori de la ora inițială pentru a vedea portul la prânz. Conturul stradal provine din [f1-circuits](tracks/LICENSE.txt). Panta, tribunele și clădirile sunt aproximări procedurale, iar linia boxelor este adaptată la geometria comună a simulatorului. Pentru regenerare folosește Python 3 cu NumPy, Pillow și fontul DejaVu Sans Bold, apoi rulează `python3 generate_circuit.py monaco`.

Pentru un circuit nou, adaugă o intrare după modelul Silverstone în `tracks/circuits.json` și conturul în `tracks/<id>_lonlat.json`. Folosește perechi longitudine/latitudine în sensul cursei, începând pe linia de start, cu primul punct repetat la final. Generatorul aliniază prima porțiune dreaptă cu boxele comune. Cele trei valori `drs` sunt fracțiuni de tur pentru detecție, activare și final. Rulează `python3 generate_circuit.py <id>` și include directorul generat în proiect.

Simulator 3D interactiv de Formula 1 pe timp de noapte, dezvoltat în **C++17** și **OpenGL 4.1 Core Profile**, cu circuit generat pe spline-uri Catmull-Rom, adversari AI competitivi, sistem de Pit Stop cu mecanici animați și pipeline modern de iluminare și post-procesare în timp real.

## Setări grafice și rezoluție

Deschide **Graphics...** din meniul principal, din pauză sau din panoul **H**. Alege nivelul de calitate și procentul de randare, apoi apasă **Apply**. Implicit, jocul pornește pe **High** la **100%**. În pachetele Linux și Windows, **Apply** și închiderea normală a jocului salvează preferințele în `settings.json`, lângă executabil. Extrage arhiva într-un dosar în care ai drept de scriere. Fișierul include grafica, sunetul, comenzile și opțiunile HUD. Pentru a reveni la valorile implicite, închide jocul și redenumește fișierul. La rularea cu parametri grafici expliciți precum `--size` sau `--preset`, jocul omite salvarea automată la ieșire.

| Nivel | Umbre | Reflexii pe asfalt ud | Ceață | Ploaie |
|---|---|---|---|---|
| Low | 1024 × 1024 | Fără reflexii planare sau SSR | Dezactivată | 45% |
| Medium | 1536 × 1536 | Planare la 1/3 pe fiecare axă | Celule de 14 px, fără raze | 70% |
| High | 2048 × 2048 | Planare și SSR la 1/2 pe fiecare axă | Celule de 12 px, cu raze | 100% |

Toate nivelurile activează TAA. Medium și High activează și SSAO și bloom. High activează și parallax. Poți regla separat efectele în panoul **H**. Dacă modifici doar **Render scale**, reglajele individuale se păstrează. Pentru a reveni la valorile presetate, selectează din nou nivelul dorit.

**Temporal Upscaling (TAAU)** combină cadre succesive pentru a reconstrui scena la rezoluția ferestrei. La o scară sub 100%, compară imaginea cu **Legacy TAA**. **CAS sharpening** reglează claritatea între 0 și 1. Începe cu 0,55 și redu valoarea dacă apar contururi prea accentuate. **Anisotropic filtering** păstrează detaliile asfaltului privit din unghi mic. Alege între 1× (oprit) și 16×, în limita suportată de placa video.

În panoul **H**, **Auto-exposure (eye adaptation)** adaptează treptat luminozitatea la intrarea și ieșirea din tunelul de la Monaco. Cu opțiunea activă, **Exposure compensation** ajustează rezultatul automat. Dezactiveaz-o pentru expunere fixă. În **Volumetric fog**, reglează densitatea, **Height falloff** pentru scăderea cu altitudinea și **Fog variation** pentru neuniformitate. **Light shafts** și **Shaft strength** controlează razele de lumină. Pentru a reduce costul GPU, încearcă Medium sau dezactivează razele.

**Render scale** variază între 50% și 100% pe fiecare axă. La 80% pe un ecran de 1280 × 800, scena se randează la 1024 × 640, iar interfața rămâne la 1280 × 800. **Native** revine la 100%. Panoul **F6** afișează ambele rezoluții.

În **Graphics...**, activează **Automatic resolution scaling** pentru oricare dintre cele trei presetări. Alege 30, 60, 90, 120 sau 144 FPS și limitele de scalare între 50% și 100%. Implicit, modul automat urmărește 60 FPS în intervalul 60–100%. La prima pornire, scalarea este manuală. Ulterior, jocul reia modul salvat. Opțiunea `--dynamic` activează scalarea automată la lansare. Ținta controlează rezoluția, fără să limiteze FPS. Sincronizarea verticală și frecvența monitorului pot limita frecvența afișată.

**F6** afișează ținta, intervalul, rezoluția activă și durata medie filtrată pe GPU. Dacă temporizările GPU nu sunt disponibile, se folosește durata cadrului. Scena ocupă o regiune variabilă din texturile alocate la limita maximă. Istoricul TAA păstrează dimensiunile cadrului anterior, iar meniurile și HUD-ul rămân la rezoluția ferestrei.

Poți alege nivelul și procentul și la lansare. Benchmark-ul include setările și dimensiunile scenei în fișierul CSV.

```sh
./opengl_app --preset medium --scale 80 --overlay
./opengl_app --benchmark medium-80.csv --preset medium --scale 80
./opengl_app --preset high --dynamic --target-fps 60 --min-scale 60 --max-scale 100 --overlay
./opengl_app --benchmark adaptive.csv --preset high --dynamic --target-fps 60
```

## Comenzi și informații pe pistă

În meniul principal sau în pauză (**Esc**), alege sursa din **Controls**. **Auto (Both)** acceptă tastatura și controllerul simultan. **Keyboard** folosește doar tastatura pentru pilotaj. **Gamepad / Wheel** folosește doar dispozitivul conectat. Dacă îl deconectezi, revino la **Auto** sau **Keyboard**. În **H → Controller / Wheel** poți schimba sursa, remapa tastele și butoanele (`Key & Controller Bindings`), activa vibrațiile (**Controller rumble**), verifica semnalele și regla zona moartă, curba direcției și inversarea pedalelor.

Recordurile personale pe circuit și compus de pneuri (timpul pe tur, sectoarele S1–S3 și condiția pistei) se salvează automat în `records.json`, alături de `settings.json`, și pot fi vizualizate sau resetate din **H → Lap Records & Leaderboard**, din **Live Timing** și din meniul principal.

| Acțiune | Gamepad | Volan / joystick fără profil GLFW |
|---|---|---|
| Direcție | Stick stâng, orizontal | Axa 0 |
| Accelerație / frână | RT / LT | Axele 2 / 3 pentru pedale separate |
| Treaptă inferioară / superioară | LB / RB | Butoanele 4 / 5 |
| ERS / frână de mână sau ambreiaj la start | A / B | Butoanele 0 / 1 |
| Limitator boxe / DRS | X / Y | Butoanele 2 / 3 |
| Cameră / pauză | Back / Start | Butoanele 6 / 7 |

Numerotarea axelor și butoanelor începe de la 0. Pe un gamepad, stânga și dreapta pe D-pad permit privirea laterală. Verifică pedalele în panoul **H** înainte de cursă, deoarece ordinea axelor poate varia între modele.

În camerele de urmărire (**V**), activează **H → Broadcast HUD** pentru mini-harta circuitului. Vezi pozițiile piloților, sectoarele, zona DRS și sectoarele sub steag galben. La sfârșitul unui sector, diferența **vs PB** compară timpul cu propriul record anterior. O valoare negativă indică timp câștigat. Mov indică recordul sesiunii, verde un record personal și galben un sector mai lent.

**Dry Clear** menține pista uscată. **Dynamic Weather** începe pe uscat și trece treptat la ploaie. În sesiune, deschide **H → Weather Director / Forecast** pentru a regla viteza schimbărilor sau a selecta manual ploaia.

## Performanță și benchmark

**F6** afișează sau ascunde panoul de performanță în meniu, pe pistă și în reluări. Poți porni aplicația cu `--overlay` sau activa opțiunea din panoul **H**. Graficul acoperă ultimele 120 de cadre măsurate. P95 indică timpul sub care se încadrează 95% dintre cadre. Pentru 60 FPS, bugetul este de 16,67 ms pe cadru.

Timpul de cadru include prezentarea imaginii. Timpul CPU acoperă actualizarea și trimiterea comenzilor până la procesarea evenimentelor și prezentare. Timpii GPU sunt în milisecunde și acoperă randarea 3D, inclusiv postprocesarea. CPU și GPU pot lucra simultan. Planar include ceața din reflexie, iar Effects include cerul, ploaia și elementele transparente. Dacă driverul nu oferă temporizatoare GPU, câmpurile respective rămân goale.

Scene draws numără apelurile de desenare ale scenei, inclusiv umbrele și postprocesarea. Un apel multi-draw se numără o dată. Main models și Mesh triangles numără modelele și triunghiurile trimise pentru vederea principală înainte de rezultatul testelor de ocluzie. Pinii sunt numărați separat.

Pentru a compara două versiuni, rulează fiecare din terminal cu un nume de fișier nou, la aceeași rezoluție și pe același sistem.

```sh
./opengl_app --benchmark baseline.csv
./opengl_app --benchmark candidate.csv
```

Fără nume de fișier, rezultatele se salvează în `benchmark.csv` în directorul de lansare. Programul refuză suprascrierea. **Esc** întrerupe testul. Păstrează dimensiunea ferestrei pe durata rulării.

Testul parcurge trei sectoare pe fiecare circuit, pe uscat și pe ploaie, la prânz. Camera și mașinile urmează trasee fixe la pas de 1/60 s. Fiecare sector are 16 cadre de încălzire și 64 măsurate. Testul dezactivează sincronizarea verticală și exclude interfața, sunetul și simularea cursei. La finalul fiecărui scenariu, terminalul afișează FPS, mediana și P95 pentru durata cadrului și medianele CPU și GPU. CSV-ul conține un rând pentru fiecare cadru măsurat. În modul automat, fiecare scenariu pornește de la valoarea `--scale` încadrată între limite. Reglarea include încălzirea, iar statisticile includ doar cadrele măsurate. Coloanele `scale_percent`, `render_width`, `render_height` indică valorile folosite de fiecare cadru. Coloanele `world_draws`, `world_cpu_ms` și `World_ms` măsoară apelurile de desenare, timpul de trimitere pe CPU (inclusiv eventualele așteptări ale driverului) și timpul GPU pentru geometria opacă din vederea principală. Umbrele și reflexiile plane au faze separate.

## Startul cursei

Alege pilotul (grila completă F1 2026: 20 de piloți / 10 echipe), distanța cursei (5, 10, 20 de tururi sau distanța completă a circuitului), anvelopele de start, camera și modul de ambreiaj, apoi **START GRAND PRIX** pentru a selecta modul de alcătuire a grilei: **Basic Grid Order** (ordine implicită P1–P20), **One-Shot Qualifying** (1 tur lansat pe circuit liber, cu ceilalți 19 piloți simulați ca *ghost cars* translucide fără coliziune) sau **Knockout Qualifying Q1 / Q2 / Q3** (3 etape eliminatorii a câte 1 tur lansat, ca în Formula 1: Q1 elimină ultimele 5, Q2 elimină următoarele 5, Q3 Top 10 pentru Pole Position). Pe grilă, dozează `W` pentru a menține turația în zona optimă (9.400–11.000 RPM) pe bara LED; turația prea mică îneacă pornirea, iar turația prea mare provoacă patinaj. Cele cinci lumini roșii se aprind succesiv cu semnal sonor și se sting simultan după o pauză aleatorie. Poți lăsa ambreiajul pe automat sau poți ține `Ctrl stânga` pe grilă și să-l eliberezi după stingerea luminilor (eliberarea prematură aduce penalizare de +5s pentru *Jump Start*). `V` schimbă camera inclusiv pe grilă, `R` reia turul de calificări, iar `F2` revine la meniul de start. **Free Practice** păstrează explorarea liberă și toate modurile de cameră.

## Funcționalități principale

- **Scenă F1 completă (`models/f1_circuit/`)**:
  - Circuitul GP Monza de 5.793 km, cu șicanele Rettifilo, Roggia și Ascari, cele două Lesmo și Curva Alboreto. Spline-ul este reconstruit din coordonate geografice, iar lățimea pistei în simulare este de 14 m. [Datele traseului și licența](tracks/LICENSE.txt)
  - **4 monoposturi F1 detaliate** (aripă față cu *endplates*, nas conic, *Halo*, cască pilot, *sidepods*, *airbox* cu *T-Cam*, *shark fin*, difuzor spate, eleron DRS și lumină de ploaie/ERS pulsatorie) cu **3 livery-uri distincte** și roți independente (`wheel_fl/fr/rl/rr`).
  - Tribună principală cu spectatori animați (`crowd.obj`), clădirea boxelor, turn de control, `6` stâlpi de nocturnă, panouri de frânare la 150/100/50 m, tribune în viraje, pasajul istoric înainte de Ascari și arbori randați prin GPU instancing.
- **Moduri de simulare și cameră**:
  - **Free Cam**, **Chase**, **Cockpit** și **T-Cam** (`V`), **Drive Mode** (`C`) cu fizică de accelerație/frânare/drift la `120 Hz` și **Presentation Tour** (`P`).
  - **Adversari AI**: viteză competitivă (`88–94%` din viteza maximă a jucătorului), anticiparea virajelor prin *lookahead* multi-punct, aspirație (*slipstream*), depășiri pe culoare libere și slider live **AI Pace** (`0.75x–1.30x`).
  - **Sistem Pit Stop**: fiecare monopost are un garaj numerotat în ordinea intrării pe linia boxelor și patru mecanici proprii. Oprirea în boxa proprie (sub 7,5 m/s) activează ridicarea pe cricuri, animația celor 4 mecanici, montarea unui set nou de pneuri și resetarea uzurii. Pe uscat, **Soft** oferă cel mai bun ritm, **Medium** echilibrează ritmul și durata de viață, iar **Hard** rezistă cel mai mult. **Inter** oferă cea mai bună aderență între 10% și 60% umezeală, iar **Wet** peste 60%.
- **Grafică și efecte în timp real**:
  - Iluminare **Blinn-Phong** cu **Forward+ tiled lighting** (127 lumini punctiforme), lumină direcțională (lună/soare) cu **Shadow Mapping PCF 3×3**, și far spot.
  - Pipeline **HDR** cu **Bloom** (filtru gaussian la jumătate din rezoluție), tone mapping **ACES Filmic**, **SSR** pe asfalt umed, **TAA**, **ceață volumetrică** cu 32 de straturi preintegrate pe celule de 12×12 pixeli (High) sau 14×14 (Medium) și celule de 16×16 în reflexiile plane, dispersie a luminii și densitate variabilă, **Motion Blur**, **Parallax Mapping**, ciclu zi–noapte, ploaie cu vânt și spray de la roți.
  - **Frustum culling** pentru mașini, decor și sectoare de pistă, calculat separat pentru camera principală, reflexii și umbre. În panoul `H`, opțiunea **Frustum culling** permite compararea numărului de triunghiuri trimise la randare. Pinii sunt filtrați separat pentru camera principală și umbre, apoi desenați cu `glDrawElementsInstanced`. Reflexiile planare pe asfaltul ud omit pădurea de pini.
  - **Gruparea geometriei** reutilizează vârfurile OBJ cu aceeași poziție, normală și coordonate UV. Geometria extinsă este împărțită în celule de 32 m și trimisă prin multi-draw după testul de vizibilitate. Obiectele statice sunt ordonate după proprietățile materialelor. Roțile cu detalii medii sau reduse și mecanicii sunt desenate în grupuri de până la patru instanțe, cu transformări curente și anterioare separate.
  - **Occlusion culling** pentru mașini și echipele de mecanici aflate la peste 60 m în adâncimea vederii. Camera principală și reflexia testează separat volumele față de adâncimea decorului opac din cadrul curent. Dacă rezultatul GPU întârzie, obiectul este desenat. Panoul `H` permite dezactivarea opțiunii și afișează numărul de teste din vederea principală.
  - **Mesh quantization** la încărcarea pe GPU. Modelele cu dimensiuni de maximum 160 m pe fiecare axă folosesc poziții și normale pe 16 biți. Coordonatele UV din intervalul [0, 1] sunt comprimate pe 16 biți, iar cele repetitive păstrează precizia originală. Modelele mai mari păstrează pozițiile și UV în virgulă mobilă și folosesc normale pe 10 biți per componentă. Indicii ocupă 16 biți pentru cel mult 65.536 de vârfuri. Formatul OBJ rămâne neschimbat.
  - **SSR** pe suprafețe umede folosește până la 24 de pași adaptivi și reconstrucție bilaterală la rezoluția scenei. Adâncimea limitează transferul reflexiilor peste contururi. Iarba, pietrișul, copacii și zonele acoperite integral de reflexia plană sunt excluse din trasarea razelor.
  - **Level of detail (LOD)** pentru pini și roți (trei niveluri), caroserii și spectatori (două niveluri). Selecția folosește dimensiunea estimată în pixeli, cu o marjă de 10% pentru a evita schimbările repetate la limită. La trecerea între niveluri vecine, modelele se schimbă treptat în 140 ms prin dithering. Spectatorii din viraje dispar gradual între 260 și 280 m. La salturi mari ale camerei, nivelul se schimbă imediat. Umbrele și reflexiile folosesc doar nivelul dominant. Panoul `H` permite dezactivarea separată a tranzițiilor (`Smooth LOD transitions`) sau a întregului sistem LOD și afișează distribuția pinilor pe niveluri.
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

*(Opțional, regenerarea asset-urilor 3D și a texturilor: `python3 generate_f1_scene.py && python3 generate_extra_assets.py && python3 generate_lod.py`.)*

### Pregătirea arhivelor Linux și Windows

După compilarea ambelor versiuni, verifică executabilele `Simulator/opengl_app` (Linux, cu bibliotecile din `$ORIGIN/lib`) și `opengl_app.exe` (Windows x64, în rădăcina proiectului). Din rădăcina depozitului, rulează `python3 scripts/package_release.py`. Scriptul împachetează executabilele existente și folosește resursele urmărite de Git din `Simulator/` și sursele shaderelor din `shaders/`. Fișierele personale `settings.json` și `imgui.ini` sunt excluse. Extrage fiecare arhivă într-un dosar gol și testează prima pornire înainte de distribuire.

## Reluări instantanee

Apasă **F4** în timpul unei sesiuni sau alege **Instant Replay** din meniul de pauză. Reluarea acoperă până la 12 secunde și urmărește monopostul selectat. Camerele fixe de pe marginea pistei se schimbă automat, inclusiv în tunelul de la Monaco.

Folosește **Space** pentru pauză, **← / →** pentru a sări câte două secunde și butonul **1x / 0.5x** pentru viteză. Poți derula și din cronologie. Apasă **Esc** sau **F4** ca să revii la sesiune din același moment.

## Controale rapide

| Tastă / Control | Acțiune |
|---|---|
| `W` `A` `S` `D` + `Mouse` | Mișcare și orientare în Free Cam (`Shift` = viteză 3x) |
| `C` | Intră / ieși din **Drive Mode** (`W`/`S` accelerație/frână/marșarier, `A`/`D` direcție, `Shift` frână de mână) |
| `←` / `→` | Ține apăsat pentru privire laterală în Cockpit sau T-Cam |
| `V` / `P` | `V` parcurge **Chase → Cockpit → T-Cam → Free**. În Drive ciclul revine la Chase. `P` comută Presentation Tour |
| `B` / `R` | Schimbă monopostul focalizat / resetează mașina pe pistă |
| `E` / `G` | **E** pornește service-ul la boxa proprie sub 7,5 m/s. **G** trimite mașina direct în Pit Box doar în Free Practice |
| `Space` | Pauză / reluare mașini |
| `H` / `Tab` | Afișează / ascunde panoul de control ImGui / capturează-eliberează cursorul |
| `U` / `Y` | Selectează următorul compus / confirmă sau anulează **Box This Lap**. Selectorul **Next Pit Tyre Compound** permite alegerea directă, inclusiv a compusului curent |
| `N` | Oprește sau repornește sunetul |
| `I` | Cere pe Team Radio delta, ecartul față de lider și prognoza pe termen scurt |
| `J` | Afișează / ascunde **Live Timing / Leaderboard** în Drive Mode și Chase Camera |
| `Q` | Deschide / închide DRS în Drive Mode când este disponibil |
| `Left Alt` | Ține apăsat cu accelerația pentru ERS Boost în Drive Mode. Frânarea cu `S` reîncarcă bateria |
| `M` | Activează / dezactivează limitatorul de **80 km/h** în Pit Lane în Drive Mode |
| **Driving assists** (ImGui) | ABS, Traction Control (**Off / Medium / Full**) și Dynamic Racing Line în Drive Mode |
| `1` `2` `3` `4` | Mod randare: `Solid`, `Wireframe`, `Point`, `Flat/Smooth shading` |
| `K` / `L` | Comută reflectoarele (`Floodlights`) / farul spot al mașinii |
| `F` / `-` / `=` | Comută ceața volumetrică / ajustează densitatea. În panoul `H`, `Height falloff` controlează scăderea densității cu altitudinea, iar `Fog variation` reglează neuniformitatea ceții. |
| `O` / `[` / `]` | Comută Bloom / ajustează expunerea (`Exposure`) |
| `T` | Schimbă ora cerului (noapte, răsărit, zi, apus) |
| `Z` / `X` | Scalează monopostul focalizat (`0.5x – 2.0x`) |
| `Esc` | Închide aplicația |

Zona DRS de pe linia dreaptă principală traversează Start/Finish și se configurează în `track.drs_zone_gl` din `scene_coords.json`. Eligibilitatea se verifică la linia de detecție și la activare cu un interval sub 1 s și umiditate sub 10%. Frânarea, ieșirea din zonă și steagul galben închid DRS. Depășirea sub galben și viteza peste limită în Pit Lane adaugă câte 5 s. Penalizările se execută înaintea schimbului de pneuri, când ajungi în boxă prin Pit Lane.

În **Weather Director / Forecast** poți regla viteza vremii dinamice sau alege o stare prin **Manual Override**. Prognoza acoperă următoarele trei minute de cursă, în intervale de 30 de secunde. Spray-ul și aderența urmăresc apa rămasă pe pistă în timpul uscării.

În **Team Radio** găsești ultimele opt transmisii și opțiunile audio. Motorul, pneurile, vibratorile/bordurile dependente de viteză, pietrișul, impacturile, ploaia, pistolul pneumatic, tonurile radio și click-urile subtile din meniu sunt sintetizate în timp real prin miniaudio 0.11.23. În **Audio** poți regla volumul general și nivelurile motorului, mediului și efectelor. Vocea opțională pe Linux folosește `espeak-ng` sau `spd-say`. Bannerul și istoricul funcționează și în modul silențios.

Panoul **Tire telemetry** arată temperatura suprafeței și a miezului pentru fiecare roată, contactul cu pista și starea pneului. În **Dynamic Racing Line**, verde înseamnă accelerație, galben ridicarea accelerației, iar roșu frânare. Recomandarea ține cont de viteza și aderența curente.

Pentru detalii tehnice complete (arhitectură, algoritmi, structuri de date și model grafic), consultați [docs/documentatie-proiect.pdf](docs/documentatie-proiect.pdf).

## Grand Prix race control

A persistent stopped or off-track car triggers a virtual safety car. Multiple incidents or a longer obstruction deploy the physical safety car. Follow its single-file queue and the target speed in the HUD. The VSC delta is measured against a 24 m/s reference after a three-second braking allowance. Pit entry closes for the first ten seconds of SC deployment. Cars already committed can complete their stops.

Race Control calls the safety car in after the incident clears. The field returns to green as the safety car reaches the pit straight. A prolonged obstruction can suspend the race. After eight seconds the field reforms in race order for the five-light restart. The interrupted lap is restarted, with tyre condition and pending penalties retained.

Blue flags warn a driver when a car about to lap them is within 80 m. AI backmarkers ease off. Three separate four-wheel track-limit excursions incur five seconds. Passing a running car under caution or entering a closed pit lane also incurs five seconds. These are simulator thresholds. For a live demonstration, open **Race director** in the control panel during a Grand Prix.

### AI race strategy

At pit entry, an AI chasing a nearby rival on worn tyres can stop early for an undercut if its projected rejoin is clear. If the rival pits first and the chasing car still has usable tyres, it can extend for one lap and box on the next pass. Weather crossovers and damaged tyres take priority. The team weighs standing water against the next 30 seconds of forecast, and chooses a dry compound according to the distance remaining.

Blue-flagged AI cancels attacks and defence, then lifts on a straight while leaving space for the pass. Wet conditions, worn tyres and close battles increase the chance of a missed apex and a brief loss of speed. Team Radio reports nearby strategy calls and mistakes as they happen.

### Collision damage

The speed into a contact and its location determine damage. A nose-first impact can tear off the front wing. Floor damage reduces downforce at speed and increases drag. A hit near a wheel damages that tyre and can puncture it. A punctured car loses grip, slows down and can limp to the pits. Check **Tire telemetry** for wing, floor and individual tyre condition.

A tyre change clears punctures. Replacing a damaged front wing adds four seconds to the stop. Floor damage lasts for the session. Race control monitors slow punctured cars on the circuit and can escalate a persistent obstruction through the existing caution system.
