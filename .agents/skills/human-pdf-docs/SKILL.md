---
name: human-pdf-docs
description: Generează documentație tehnică și de proiect în PDF cu Typst. Folosește skill-ul pentru documentație, specificații, ghiduri și rapoarte cerute în PDF prin Typst.
---

# Human PDF Docs (Typst)

## Redactare

- Scrie direct. Alternează propozițiile scurte cu explicații mai detaliate acolo unde subiectul o cere. Evită preambulurile și concluziile generice.
- Explică rolul și decizia din spatele implementării. Continuă cu fluxul, detaliile tehnice și cazurile limită care ajută cititorul.
- Folosește bold pentru termeni-cheie, nume de fișiere, comenzi sau stări. Evită să începi fiecare punct din listă cu aceeași formulă.
- Lasă conținutul să determine lungimea și structura secțiunilor.

## Layout

- Folosește A4 cu margini între 20 și 24 mm, spațiu clar între paragrafe și text de aproximativ 10,5 pt.
- Alege un font lizibil pentru text și unul monospațiat pentru cod. Păstrează fundalul alb, tonurile neutre și o singură culoare discretă de accent.
- Folosește tabele pentru comparații și informații de consultat rapid. Păstrează exemplele de cod scurte și indică limbajul.
- Ține titlurile împreună cu primul paragraf sau bloc din secțiune. Grupează casetele scurte de tip notă când încap pe o pagină.

## Flux de lucru

1. Pornește de la [template-ul proiectului](../../../docs/doc-template.typ). [Exemplul](../../../docs/overview.typ) arată cum se importă `doc-layout` și `note-box`.
2. Scrie conținutul în fișierul `.typ` și rulează `typst compile` cu sursa și calea PDF cerută.
3. Verifică rezultatul compilării și rezolvă erorile sau avertismentele de font. Deschide PDF-ul și verifică paginarea, lizibilitatea și calea fișierului livrat.
