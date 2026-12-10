# BorbaDraw

**Vector illustration for Arch Linux and Windows, with the BORBA look.**

![Poster drawn by BorbaDraw: a PowerClip globe with gradient waves inside a sunburst array, text set on an arc, a dimension line, weld, trim and intersect, a dashed swoosh with arrow end, and the BORBA palette](docs/images/showcase.png)

<sub>Drawn entirely by BorbaDraw's own engine — PowerClip, a 48-ray circular array, radial and linear
gradients, text on a path, a dimension line, weld + contour, trim, intersect, dashes and arrow ends.
Open [`docs/examples/showcase.bdraw`](docs/examples/showcase.bdraw) to take it apart, or redraw it with
`make showcase`.</sub>

BorbaDraw is a desktop vector editor in the spirit of CorelDRAW: shapes, Bézier curves, text, layers,
pages, gradients, PowerClip, boolean shaping, bitmap tracing, and exports to SVG, PNG, print-ready PDF
and DXF. It is written in C++23 with Qt 6, organised in
domain-driven layers, and styled with the Borba Design System (midnight background, Electric Blue
accents, square corners, Inter and JetBrains Mono bundled inside the executable).

The interface is in Brazilian Portuguese by default, with English one menu away.

## Highlights

- **Drawing**: rectangles (rounded corners), ellipses, regular polygons, 2-point lines, a Bézier pen
  (click for corners, drag for smooth nodes, click the first node to close), freehand smoothed into
  curves, dimension lines with their length, and multi-line text typed directly on the canvas, with
  alignment, letter and line spacing, or set along any outline.
- **Editing**: pick, move, scale and rotate with handles; window and crossing area selection; node
  editing (smooth, symmetric and cusp nodes, add a node with a double click, turn segments into lines
  or curves); knife and eraser; convert to curves; flip; rotate 90°; duplicate; cut, copy and paste
  (also SVG pasted from other programs); undo and redo of everything, each step named in the Edit menu.
- **Arranging**: group and ungroup, PowerClip (place inside a frame), stacking order, align, distribute,
  grid arrays and arrays around a centre.
- **Shaping**: weld (union), trim (back minus front), intersect, outline to object and contours;
  combine (`Ctrl+L`) and break apart (`Ctrl+Shift+K`, holes stay with their outline); join
  curves that do not quite meet; reduce nodes; fillet, chamfer or scallop corners.
- **Pages and styles**: several pages per document, saved styles, an eyedropper that copies paint,
  and the colours of the drawing next to the brand palette.
- **Importing**: `File ▸ Import` (`Ctrl+I`) takes several pictures and drawings at once and places
  each one where you click, as in CorelDRAW; drop files or pictures from a browser onto the window,
  or paste a picture copied anywhere. Pictures come in at their physical size (PNG, JPEG, WebP, BMP,
  GIF, TIFF and every other format the Qt image plugins read). SVG import follows CSS classes,
  `use`/`symbol`, gradients, clip paths (as PowerClip) and multi-line `tspan` text; DXF import reads
  lines, polylines with arcs (bulges), circles, arcs, ellipses, splines, blocks and solid hatches.
  PDF and Illustrator files (`.ai` saved since Illustrator 9) come in as editable paths with their
  colours and outline widths, read by BorbaDraw itself (convert text to curves before saving them).
  CorelDRAW (`.cdr`, `.cmx`), EPS and older Illustrator files come in when
  [Inkscape](https://inkscape.org) is installed, which converts them behind the scenes.
- **Tracing** (`Bitmaps ▸ Trace Bitmap`, `Ctrl+Shift+T`): turns a picture into clean Bézier
  outlines — straight where the edge is straight, sharp where it turns — with a live preview that
  updates as you adjust, in the background. Presets for a *cutting outline* (a photographed piece of
  metal or wood: the backdrop is found from the border, holes through the piece are kept), logos and
  clipart (flat colours stacked without gaps), line art, sketches and signatures (centrelines) and
  photos. Automatic threshold, noise and speck removal, smoothing, corner sharpness and node count are
  all adjustable. The **magic wand** (`W`) outlines the area of an image you click.
  **Trace an area** (`Ctrl+Alt+T`) and **trace a free area** (`Ctrl+Alt+L`) trace one part of a
  picture only: drag a rectangle, or draw around the part freehand, and only what the area holds is
  traced and laid exactly over it; the picture stays, ready for the next part.
- **Production** (for metal, wood and acrylic workshops): a production sheet with cut length,
  area, pierces, weight by material and thickness and an estimated cost; G-code for plasma, laser
  and CNC tables with kerf compensation, lead-ins, holes cut before the part around them and
  circular curves as G2/G3 arcs; nesting of parts on a sheet; bridges for stencils; a clean-up that
  turns flat curves into lines and merges straight runs; and a generator of stars, gears, spirals,
  grilles, spear points and S scrolls; engraving hatches that fill an area with laser passes; QR
  codes from any text or address, merged into clean outlines to engrave or cut on plates.
- **Measuring photos**: give a photographed piece its real size by clicking two points of something
  you know the length of, and straighten a photo taken at an angle by clicking four corners.
- **Effects**: blends between two shapes and envelopes with eight handles.
- **Bitmaps**: remove the background, trim margins, crop to a shape, brightness and contrast, greyscale, black and
  white, negative, resample and compress (PNG or JPEG), and the size and resolution of each image.
- **Precision**: millimetre rulers, guides dragged out of the rulers, an adjustable grid, and snapping
  to grid, guides, page and object edges and centres, with smart guides that show what lines up
  while you drag or draw. Shift constrains angles to 15° steps. The Transform panel moves, rotates,
  scales, mirrors, resizes or skews by typed values around any of nine reference points, optionally
  as a row of copies. The wireframe view (`Shift+F9`) shows only the lines a machine cuts.
- **Bending**: the Bend tool (`G`) shapes traced ornaments and bars like hot iron: drag a line
  and the part within reach follows, fading out with distance; pulled at an end it bends the end,
  pulled in the middle it draws an arc. `[` and `]` change the reach.
- **Symbols**: turn shapes into a symbol (`Ctrl+F3`), place it many times from the Symbols panel,
  and edit it once: every instance follows, each keeping its own place, size and turn.
- **Colour**: the BORBA palette on the right edge (left click fills, right click outlines; the crossed
  swatch removes), any other colour with alpha, linear and radial gradients, dashed outlines, arrow
  and dot ends, outline width and object opacity.
- **Layers**: add, delete, rename, hide, lock, reorder, and move the selection between layers.
- **Files**: the native `.bdraw` format (versioned, compact JSON, saved atomically, files of every
  earlier version still open), export to SVG, PNG (any DPI, paper or
  transparent), PDF and DXF, print PDFs with bleed, crop marks and CMYK, export of the selection alone
  or of each layer, and a recovery copy every two minutes that is offered back after a crash (the
  newest first, the others at the next starts; a copy that cannot be read is kept aside as
  `.damaged`).
- **Comfort**: a command palette (`Ctrl+K`) over every menu command, a history panel that jumps
  back or forward to any step, Select Same (fill, outline or kind), dark and light themes.
- **Life-size printing**: a large drawing printed at 1:1 across A4, A3 or Letter sheets, with
  overlap for gluing, frames, alignment crosses and each sheet's place (A1, A2, B1…).

## The interface

![BorbaDraw with the showcase poster open and its PowerClip globe selected: toolbox, rulers, properties, layers and the BORBA palette](docs/images/main-window.png)

## Install

### Arch Linux

Every release carries the pacman package: download `borba-draw-<version>-1-x86_64.pkg.tar.zst` from
the [latest release](https://github.com/AF2B/borba-draw/releases/latest) and install it.

```bash
sudo pacman -U borba-draw-*-x86_64.pkg.tar.zst
```

To build it yourself, `make package-arch` makes the same package from the checkout (into
`dist/arch`); `make install-deps` and `make install` put `borbadraw`, its menu entry and its icon
under `~/.local` instead. `make aur` refreshes `packaging/arch/.SRCINFO` for publishing to the AUR.

### Windows

Download `BorbaDraw-v<N>-windows-x64.zip` from the
[latest release](https://github.com/AF2B/borba-draw/releases/latest), extract it and open the `.msi`
inside: the installer, in the BORBA look, puts BorbaDraw in the Start menu and on the desktop and
opens `.bdraw` files with it. A newer installer replaces the older version. The installer is not
signed yet, so Windows SmartScreen asks for confirmation on the first run.

### Updates

When a newer release is out and the computer is online, an **Update to vN** button appears at the
right of the menu bar (BorbaDraw looks at start and every six hours; `Help` has *Check for Updates*
and a switch for the automatic look). One click downloads the package, checks it against the SHA-256
GitHub publishes for it, keeps the drawing (unsaved work goes to a copy of its own, the saved file is
left alone), installs and opens BorbaDraw again with the drawing as it was. On Windows the `.msi`
replaces the program in the folder it was installed in, with its progress bar only; a hidden
waiter opens BorbaDraw again once the installer is done, installed or not, and BorbaDraw then says
how it went (installed, cancelled, another installation running, Windows to restart, or failed,
with the installer's log in `%APPDATA%\BORBA\BorbaDraw\update\install.log`). On Arch
`pacman -U` runs through `pkexec`, which asks for the password, and if it is cancelled nothing
changes. A build from source opens the release page instead.

### Releases

Releases are tagged `v<N>` (`v4`, `v5`...), one major version each. Pushing the tag runs the whole CI;
once format, static analysis, tests on Arch and Windows and both packages pass, the release is
published with the `.msi`, the `.zip` holding it, the Arch package and the CHANGELOG section of
the tag as notes.

## Use

| Tool | Keys | What it does |
|---|---|---|
| Pick | `V` | Select, move, scale (corners keep proportions; Shift frees them), rotate with the top diamond |
| Shape | `N` / `F10` | Edit the nodes and handles of a curve |
| Rectangle | `R` / `F6` | Drag a box; Ctrl keeps equal sides, Shift draws from the centre |
| Ellipse | `E` / `F7` | Same modifiers as the rectangle |
| Polygon | `Y` | Same modifiers; the side count is in the properties panel |
| 2-point line | `L` | Drag from start to end; Shift keeps 15° steps |
| Bézier pen | `B` | Click corners, drag smooth nodes; Enter, double click or right click finishes |
| Freehand | `P` / `F5` | Drag; ending where you started closes the shape |
| Text | `T` / `F8` | Click and type on the canvas; Ctrl+Enter or a click outside finishes |
| Dimension | `D` | Drag between two points to measure them |
| Measure | `M` | Drag to read length, Δx, Δy and angle |
| Eyedropper | `I` | Click an object to copy its paint to the selection |
| Magic wand | `W` | Click an area of an image to outline it; `[` and `]` change the tolerance |
| Knife | `K` | Drag a line across shapes to cut them in two |
| Eraser | `X` | Drag over shapes to rub out what the pen covers |
| Pan | `H` | Drag the view; the middle button and Space pan with any tool |
| Zoom | `Z` | Click in, right click out, drag an area |

The mouse wheel zooms at the cursor; Shift+wheel scrolls sideways and Ctrl+wheel scrolls up and down.
Help ▸ Keyboard Shortcuts (`F1`) lists every shortcut.

## Build from source

Everything goes through the `Makefile`; `make` lists the targets.

| Target | What it does |
|---|---|
| `make build` | Configure and build with `PRESET` (`release` by default; also `debug`, `asan`) |
| `make run` | Build and open BorbaDraw |
| `make test` | Every test suite: domain, application, infrastructure and interface |
| `make lint` | `clang-format` check and `clang-tidy` (built with clang, warnings are errors) |
| `make check` | Lint and tests |
| `make translations` | Refresh `translations/*.ts` from the sources |
| `make showcase` | Redraw the poster above with the engine (`docs/examples/showcase.bdraw` and its PNG) |
| `make package-windows` | On Windows with MSVC and Qt: build, test and gather the app with its Qt and Visual C++ runtime into `dist/BorbaDraw` |
| `make installer-windows` | On Windows: the `.msi` installer (WiX 5) with `.bdraw` association, checked to install every file of `dist/BorbaDraw`, and a `.zip` holding it |
| `make windows-icon` | Redraw `resources/windows/borbadraw.ico` from the SVG mark, one picture per size (needs `rsvg-convert` and `magick`) |
| `make package-arch` | On Arch: the pacman package of the checkout, into `dist/arch` |
| `make aur` | Refresh `packaging/arch/.SRCINFO` (needs `makepkg`) |

Requirements: CMake 3.28, Ninja, a C++23 compiler (GCC 14+, Clang 18+ or MSVC 2022) and Qt 6.8 or
newer with the Svg and LinguistTools modules. Catch2 is fetched at a pinned tag when it is not
installed.

## Architecture

```
include/borba/draw/   public headers, one folder per layer
src/domain/           geometry, colour, paths, shapes, the Document aggregate, arrange, snap, ports
src/application/      Editor (one method per command), History (undo/redo), Selection
src/infra/            Qt adapters: boolean operations, typesetting, painting, .bdraw, SVG, exports
src/ui/               Qt Widgets: canvas, tools, rulers, palette, panels, dialogs, main window
src/app/              main(): theme, translations, window
tools/showcase/       draws the README poster through the editor commands
tests/                one suite per layer, mirroring src/
```

Dependencies only point inwards: `ui → application, infra → domain`. The domain and application
layers are plain C++23 without Qt or I/O; the engines they need (boolean operations, text
measurement) come in through the ports in `domain/ports.hpp`. Every command of the editor produces
a new document value and commits it to the history in one step, so undo is exact and a failed
command leaves nothing behind. Expected failures are values (`std::expected`, closed error enums),
every `switch` over an enum is exhaustive, and numbers and codes with meaning are named constants.

## Licence

MIT or Apache-2.0, at your option. The bundled fonts (Inter, JetBrains Mono) are under the SIL Open
Font License 1.1.
