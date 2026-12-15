#import "doc-template.typ": doc-layout, note-box

#show: doc-layout.with(
  title: "Arhitectura modulului de procesare",
  subtitle: "Flux de date, structuri principale și decizii de implementare",
  version: "v0.1",
)

= Scop și flux general

Modulul primește date brute, le validează și le trimite la analiză. Parsarea stă într-o etapă separată, astfel încât un format de intrare nou să poată fi adăugat fără modificarea logicii de analiză.

#note-box(title: "Validarea datelor")[
  Validarea are loc la intrare. Componentele de analiză primesc date deja normalizate, iar utilizatorul află unde trebuie corectată intrarea.
]

== Compilare

```bash
typst compile docs/overview.typ build/overview.pdf
```
