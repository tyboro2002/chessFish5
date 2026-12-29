# ChessFish5 documentation

One PDF guide per part of the project. The PDFs are made from editable sources in `src/` and written to `pdf/`
(git-ignored: only the sources are in Git; run the script to get the PDFs).

| Guide | Source | Covers |
|---|---|---|
| `pdf/EloTest.pdf` | `src/EloTest.html` | ChessFishEloTest and `elotest/viewer.html` |
| `pdf/CompareTest.pdf` | `src/CompareTest.html` | ChessFishCompareTest and `comparetest/viewer.html` |
| `pdf/UCIEngine.pdf` | `src/UCIEngine.html` | ChessFish5UCI: using it (part 1) and how it is built (part 2) |
| `pdf/Tests.pdf` | `src/Tests.html` | ChessFishTests: every test group and every position it uses |
| `pdf/Timing.pdf` | `src/Timing.html` | ChessFishTiming, its settings and noise, timing versions, and `timing/viewer.html` |
| `pdf/NNUE.pdf` | `src/NNUE.html` | the NNUE evaluation: how it works (part 1), and ChessFish5's implementation (part 2): features, network, data generator, trainer, the net in the engine, speed, results |

## Changing a guide

1. Open the guide in `src/` (Visual Studio, VS Code, Notepad…) and edit the text.
2. Preview: open the `.html` file in your browser and refresh after each change.
3. Make the PDFs, in a WSL (or Linux) terminal in the project folder:

   ```bash
   bash docs/build_pdfs.sh            # every guide: docs/src/*.html -> docs/pdf/*.pdf
   bash docs/build_pdfs.sh EloTest    # one guide
   ```

The script uses Chrome or Chromium if it is installed in Linux/WSL; otherwise, under WSL, it uses
Microsoft Edge from Windows, so nothing has to be installed. To pick a browser: `CHROME=/path/to/chrome bash docs/build_pdfs.sh`.

## The building blocks

The guides are plain HTML with a shared style (`src/guide.css`). Copy what you need from the existing guides:

```html
<h2>3 · Running it</h2>                         <!-- section title (red line above) -->
<h3>Stopping and continuing</h3>                <!-- sub-title -->
<p>Normal text with <b>bold</b>, <i>italic</i> and <code>code</code>.</p>

<ul><li>bullet</li></ul>
<ol class="steps"><li>numbered step (red circles)</li></ol>

<div class="note"><p>Red box: a warning.</p></div>
<div class="tip"><p>Grey box: a tip.</p></div>

<pre>a block of code or console output</pre>
<pre class="term"><b>typed by you</b>
engine output</pre>       <!-- dark terminal block -->

<table>
<tr><th>Setting</th><th>What it does</th></tr>
<tr><td><code>GAMES</code></td><td>…</td></tr>
</table>

<figure><img src="img/my_screenshot.png">
<figcaption>Caption under the picture.</figcaption></figure>

<div class="cols"> …two or three things side by side… </div>
<div class="section pb"> …starts on a new page… </div>
```

Write `&lt;` and `&gt;` for `<` and `>` in text, and `&amp;` for `&`.

## Screenshots

Pictures are in `src/img/`. To update one, take a screenshot (Win+Shift+S) of the viewer page, save it as a PNG
over the old file (or under a new name and change the `src="img/…"`), and run the script again.
Screenshots look sharpest when taken with the browser zoomed to about 150%.

## Adding a guide

1. Copy an existing guide in `src/`, e.g. `EloTest.html` to `Board.html`.
2. Change the `<title>`, the footer line `@page { @bottom-left { content: "…" } }` near the top, and the cover.
3. Replace the content and run `bash docs/build_pdfs.sh`: it makes `docs/pdf/Board.pdf` too.

`src/fonts/` holds the fonts (Inter, DejaVu Sans Mono; both free licences), so the PDFs look the same on any PC.

## Board pictures (Tests guide)

The chess boards in `src/Tests.html` are SVG files in `src/img/tests/`, made by `tools/test_boards.py`
from the positions listed in that script. It needs Python with python-chess (`pip install chess`):

```bash
python3 docs/tools/test_boards.py    # rewrites docs/src/img/tests/*.svg
```
