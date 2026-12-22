#let accent = rgb("#bf0000")
#let ink = rgb("#16181d")
#let muted = rgb("#5a5f69")
#let surface = rgb("#faf7f7")
#let border = rgb("#e2dada")
#let code-fonts = ("DejaVu Sans Mono", "Liberation Mono", "JetBrains Mono")

#let doc-layout(
  title: "Documentație",
  subtitle: none,
  version: none,
  author: none,
  logo: none,
  body,
) = {
  set document(title: title, author: if author != none { author } else { "" })
  set page(
    paper: "a4",
    margin: (top: 24mm, bottom: 24mm, left: 22mm, right: 22mm),
    header: context {
      if counter(page).get().first() > 1 {
        set text(size: 8.5pt, fill: muted)
        grid(columns: (1fr, auto), title, if version != none { version })
        v(2pt)
        line(length: 100%, stroke: 0.5pt + border)
      }
    },
    footer: context {
      if counter(page).get().first() > 1 {
        set text(size: 8.5pt, fill: muted)
        line(length: 100%, stroke: 0.5pt + border)
        v(4pt)
        grid(
          columns: (1fr, auto),
          if author != none { author } else { [] },
          [Pagina #counter(page).display() / #counter(page).final().first()],
        )
      }
    },
  )

  set text(
    lang: "ro",
    font: ("DejaVu Sans", "Liberation Sans", "Inter", "Arial"),
    size: 10.5pt,
    fill: ink,
  )
  set par(leading: 0.65em, spacing: 1.15em, justify: false)
  set heading(numbering: "1.1")
  show heading.where(level: 1): it => block(
    above: 1.2em,
    below: 0.6em,
    sticky: true,
    breakable: false,
  )[
    #set text(size: 15pt, weight: "bold", fill: ink)
    #it
    #v(0.2em)
    #line(length: 42pt, stroke: 1.5pt + accent)
  ]

  show heading.where(level: 2): it => block(
    above: 1em,
    below: 0.4em,
    sticky: true,
    breakable: false,
  )[
    #set text(size: 12pt, weight: "bold", fill: ink)
    #it
  ]

  show raw: set text(font: code-fonts, size: 9.2pt)
  show raw.where(block: true): it => block(
    fill: surface,
    stroke: 0.6pt + border,
    radius: 4pt,
    inset: 10pt,
    width: 100%,
    above: 0.4em,
    below: 0.4em,
  )[#it]

  show raw.where(block: false): it => box(
    fill: surface,
    stroke: 0.5pt + border,
    radius: 3pt,
    inset: (x: 4pt, y: 1pt),
  )[#it]

  block(width: 100%, height: 100%)[
    #if logo != none [
      #grid(
        columns: (1fr, auto),
        align: (left + horizon, right + horizon),
        [
          #if version != none [
            #text(size: 9.5pt, weight: "bold", fill: accent)[#upper(version)]
          ]
        ],
        logo,
      )
    ] else if version != none [
      #text(size: 9.5pt, weight: "bold", fill: accent)[#upper(version)]
    ]

    #v(1fr)

    #line(length: 64pt, stroke: 2.5pt + accent)
    #v(0.8em)
    #text(size: 26pt, weight: "bold", fill: ink)[#title]
    #if subtitle != none [
      #v(0.6em)
      #text(size: 12pt, fill: muted)[#subtitle]
    ]
    #v(1.1em)
    #line(length: 100%, stroke: 1.2pt + accent)

    #v(1.3fr)

    #if author != none or version != none [
      #block(
        fill: surface,
        stroke: (left: 3pt + accent, rest: 0.5pt + border),
        radius: 4pt,
        inset: 14pt,
        width: 100%,
      )[
        #if author != none [
          #text(size: 9pt, weight: "bold", fill: accent)[AUTOR]
          #v(0.2em)
          #text(size: 11pt, weight: "bold", fill: ink)[#author]
        ]
        #if author != none and version != none [
          #v(0.6em)
        ]
        #if version != none [
          #text(size: 9pt, weight: "bold", fill: accent)[PROIECT]
          #v(0.2em)
          #text(size: 10pt, fill: ink)[#version]
        ]
      ]
    ]
  ]
  pagebreak()

  body
}

#let note-box(title: "Notă", body) = block(
  fill: surface,
  stroke: (left: 3pt + accent, rest: 0.5pt + border),
  radius: 3pt,
  inset: (x: 12pt, y: 9pt),
  width: 100%,
  breakable: false,
  above: 0.4em,
  below: 0.4em,
)[
  #text(weight: "bold", fill: accent)[#title]
  #v(0.25em)
  #body
]
