# Il manuale

Il testo sta in `resources/manuale/manuale.xml` e le figure accanto, in PNG. Lo usano sia il pannello dell'app (`F1`, `src/app/ManualPanel.*`) sia il PDF: si corregge una volta sola. Chi aggiunge o cambia una funzione aggiorna anche il manuale, e la data in cima al file.

## Etichette

- `<chapter id t>`: un capitolo. L'`id` serve ai rimandi e a `F1` (`MainComponent::manualTopicUnderMouse`).
- `<h2>`, `<h3>`, `<p>`, `<p class="lead">`, `<ul>`, `<ol>`, `<table>`: come in HTML. Nelle tabelle `class="w1"` stringe la prima colonna, `class="ks"` è per i tasti.
- `<div class="tip">` e `<div class="warn">`: un riquadro con un consiglio o un avviso.
- `<b>` grassetto, `<i>` una voce dell'interfaccia, `<k>` un tasto, `<c>` un file o un comando.
- `<ref id="..."/>`: un rimando, scritto da solo con numero e titolo del capitolo.
- `<fig id cap w>`: la figura `id.png`, larga `w` percento della pagina. Dentro, `<pt x y>` mette un numero sulla figura, in percento, e una riga nella legenda.

`ManualTests.cpp` controlla che rimandi e figure esistano.

## Il PDF

    python3 docs/manuale/genera.py "Manuale Ondaria.pdf"

Servono `node` con `playwright` e il modulo Python `pypdf`. Il PDF non sta nel repository.
