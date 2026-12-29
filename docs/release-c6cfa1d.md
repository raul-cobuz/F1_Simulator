# Testarea pachetelor Linux și Windows pentru c6cfa1d

Executabilele au fost compilate din sursele extrase cu `git archive c6cfa1d`. Versiunea Windows folosește LLVM-MinGW x64 UCRT, GLFW 3.4 și GLEW 2.2.0. Am verificat executabilele din arhive față de rezultatele compilării și am comparat cele 31 de shadere și 280 de fișiere din `models/` pe ambele platforme. Ambele arhive exclud `settings.json` și `imgui.ini`.

## Verificări funcționale

- **Linux x86-64**. Am extras arhiva într-un dosar nou din `/tmp` și am pornit `./opengl_app` fără argumente. La prima ieșire a apărut un fișier JSON valid cu 58 de opțiuni. După schimbarea sursei de intrare și repornire, meniul a păstrat selecția.
- **Monza**. Am verificat startul pe uscat, accelerația de la tastatură, pauza, reluarea instantanee și comutarea între Keyboard și Gamepad / Wheel. Pentru startul pe ud am folosit o extracție separată și am setat ploaia și apa de pe pistă la 95% în debugger, înainte de semafor. Meniul standard permite doar start pe uscat, inclusiv în modul dinamic. Un gamepad simulat prin interfața GLFW a acționat accelerația și pauza. Testul nu acoperă un volan sau un gamepad fizic.
- **Silverstone**. În Free Practice, tasta G a inițiat oprirea la boxe. Prima rulare s-a întrerupt după intrarea la boxe. La repetare, jurnalul a confirmat montarea unui set nou de pneuri Soft și încheierea opririi.
- **Monaco**. În Free Practice, la viteză accelerată a vremii, am verificat tranziția de la uscat la burniță și ploaie puternică. HUD-ul a indicat 92% ploaie și 56% apă pe pistă.
- **Windows x64**. Am extras ZIP-ul și am folosit Wine 9 pe Linux. Am verificat meniul, încărcarea Silverstone, salvarea preferințelor și capturile automate de la Monza pe uscat și pe ud și de la Monaco pe uscat. Rămâne de verificat pe un sistem Windows nativ.
- Testele de interfață au folosit un ecran X izolat și randare software. Măsurătorile de mai jos provin dintr-o rulare separată pe GPU. Pachetul macOS nu a fost actualizat sau testat.

## Benchmark Linux

Intel Iris Xe, Mesa 25.2.8, OpenGL 4.1 Core, High, 1280 × 800, scalare fixă 100%, Temporal Upscaling și CAS 0,55. Fiecare scenariu include 192 de cadre măsurate.

```sh
./opengl_app --size 1280x800 --preset high --scale 100 --benchmark ../../bench.csv
```

| Circuit | FPS mediu uscat | P95 uscat (ms) | FPS mediu ud | P95 ud (ms) |
|---|---:|---:|---:|---:|
| Monza | 132,87 | 10,05 | 102,36 | 12,93 |
| Silverstone | 140,05 | 9,38 | 112,33 | 11,74 |
| Monaco | 122,37 | 10,67 | 97,56 | 12,79 |

## Sume SHA-256 ale arhivelor testate

```text
df4c01570e4511123e9ae304a8045155f0941900a84672bcd5f254d7f43f8fd5  Simulator-Linux-x86_64.tar.gz
cbd5b6fff68aa8e894da56107193a399f4888a1b10f0b201d5c7c345f3341fe9  Simulator-Windows-x64.zip
```
