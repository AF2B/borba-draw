# BorbaDraw

**Vector illustration for Arch Linux and Windows, with the BORBA look.**

![BorbaDraw with a rectangle, an ellipse and a polygon; the ellipse is selected](docs/images/main-window.png)

BorbaDraw is a desktop vector editor in the spirit of CorelDRAW: shapes, Bézier curves, text, layers,
boolean shaping and exports to SVG, PNG and PDF. It is written in C++23 with Qt 6, organised in
domain-driven layers, and styled with the Borba Design System (midnight background, Electric Blue
accents, square corners, Inter and JetBrains Mono bundled inside the executable).

The interface is in Brazilian Portuguese by default, with English one menu away.

## Highlights

- **Drawing**: rectangles (rounded corners), ellipses, regular polygons, 2-point lines, a Bézier pen
  (click for corners, drag for smooth nodes, click the first node to close), freehand smoothed into
  curves, and multi-line text in any installed font.
- **Editing**: pick, move, scale and rotate with handles; window and crossing area selection; node
  editing of curves (move nodes and handles, delete nodes); convert to curves; flip; rotate 90°;
  duplicate; cut, copy and paste (also SVG pasted from other programs); undo and redo of everything,
  each step named in the Edit menu.
- **Arranging**: group and ungroup, stacking order, align on edges or centres, distribute evenly.
- **Shaping**: weld (union), trim (back minus front) and intersect.
- **Precision**: millimetre rulers, guides dragged out of the rulers, an adjustable grid, and snapping
  to grid, guides, page and object edges and centres. Shift constrains angles to 15° steps.
- **Colour**: the BORBA palette on the right edge (left click fills, right click outlines; the crossed
  swatch removes), any other colour with alpha, outline width and object opacity.
- **Layers**: add, delete, rename, hide, lock, reorder, and move the selection between layers.
- **Files**: the native `.bdraw` format (versioned, readable JSON, saved atomically), SVG import
  (also by drag and drop), and export of the page to SVG, PNG (any DPI, paper or transparent) and PDF.

## Install

### Arch Linux

```bash
make install-deps
```

```bash
make install
```

`make install` puts `borbadraw`, its menu entry and its icon under `~/.local`. A `PKGBUILD` for a
system package lives in `packaging/arch/`.

### Windows

Download `BorbaDraw-windows-x64.zip` from the latest release (or from the artifacts of the CI run),
unzip it anywhere and open `borbadraw.exe`. The zip carries the Qt runtime and the BORBA fonts.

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
| Text | `T` / `F8` | Click to type; click a text to edit it |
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
| `make package-windows` | On Windows with MSVC and Qt: build, test and zip the app into `dist/` |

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
