# Changelog

## v3.5.0

- Bending a traced ornament stays smooth: only the pieces within reach of the grab are reworked
  and repainted on each move (8 400 pieces: 90 ms to 0.5 ms per move).
- Undo history keeps only what each step changed: shapes an edit leaves alone are shared with
  the steps before it (8 400 pieces: 8.5 MB to 0.07 MB per step, and every edit stops copying
  the whole drawing).
- After an edit the canvas repaints only where the drawing changed, and the shape index measures
  only the changed shapes again (releasing a bend on 8 400 pieces: 95 ms to 3 ms).
- Zooming, panning and opening paint the drawing in strips on half the cores (8 400 pieces in
  view: 79 ms to 18 ms on 6 threads); pages with text stay on one thread.
- Drawings save and open twice as fast in files five times smaller: outlines are written as
  compact text (8 400 pieces: save 218 ms to 107 ms, open 171 ms to 59 ms, 60 MB to 12 MB);
  older files still open. The recovery copy is written in the background.

## v3.4.0

- Bend tool (`G`): drag a line and it follows like hot iron; from an end it bends the end, from
  the middle it draws an arc; `[` and `]` change how far the bend spreads.
- Large, finely cut drawings respond much faster: the painted drawing is cached and reused while
  hovering and dragging, shapes out of sight are skipped, and a shape index answers clicks, area
  selection, snapping and smart guides (a click on 8 400 shapes: 39 ms to 0.04 ms).
- Picture edits run off the interface thread, and decoded pictures stay within 512 MB however
  many times a photo is edited.
- Panels refresh only when the drawing changes, not on every selection.
- `make bench` times a large traced ornament; builds and checks use half the cores by default.

## v3.3.0

- PDF and Illustrator import as editable paths, with colours, outline widths, forms and pictures.
- CorelDRAW, CMX, EPS and old Illustrator import through Inkscape, when it is installed.
- Symbols: reusable shapes placed many times; editing the symbol updates every instance.
- Transform panel: position, rotation, scale and mirror, size and skew by typed values, around
  nine reference points, with optional copies.
- Smart guides while moving and drawing, and a wireframe view (`Shift+F9`).
- QR codes ready to engrave or cut, with no extra library.

## v3.2.0

- Combine, break apart (keeping holes with their outline), join curves and reduce nodes.
- Fillet, chamfer and scallop corners.
- Measure tool (`M`): length, Δx, Δy and angle.
- History panel: jump back or forward to any step.
- Select Same: fill, outline or kind of object.
- Life-size printing across A4, A3 or Letter sheets with overlap, frames and alignment crosses.
- Engraving hatch for laser passes; trim the margins of images.
- Robustness: damaged files, random input and every command and tool are exercised by the tests.

## v3.1.0

- Production menu: production sheet (cut length, area, pierces, weight and cost by material),
  G-code export with kerf, lead-ins, cut order and arcs, nesting on a sheet, bridges for stencils,
  clean-up for cutting and a generator of ironwork parts.
- Real size of an image from two points of known distance, and perspective correction from four
  corners.
- Blend and envelope effects.

## v3.0.0

- Bitmap tracing rebuilt: Bézier outlines with corner detection, automatic threshold, backdrop
  removal with holes kept, noise and speck removal, colour tracing without gaps, centreline tracing.
- Trace dialog with a live preview computed in the background and six presets, among them a
  cutting outline for photographed pieces.
- Magic wand tool that outlines the clicked area of an image.
- One Import command for several files at once, placed with a click; pictures dropped from a browser
  and pasted from the clipboard become images.
- Bitmaps menu: remove background, crop to a shape, brightness and contrast, greyscale, black and
  white, negative, resample and compress, image information.
- SVG import reads CSS classes, `use`, `symbol`, gradients, clip paths and `tspan` lines.
- DXF import reads polyline arcs, ellipses, splines, blocks and solid hatches.
- Every image format of the installed Qt image plugins can be imported (TIFF on both systems).

## v2.0.0

- Linear and radial gradients, dashed outlines, arrow and dot ends.
- Text typed directly on the canvas, with alignment, letter and line spacing, and text set on a path.
- Node editing: smooth, symmetric and cusp nodes, add nodes, turn segments into lines or curves.
- Knife, eraser, eyedropper and dimension tools.
- PowerClip, grid and circular arrays, outline to object, contours.
- Several pages per document; saved styles; colours of the drawing in the palette.
- Image import and bitmap tracing.
- Print PDF with bleed, crop marks and CMYK; DXF import and export; export of the selection or of
  each layer.
- Recovery copy every two minutes, offered back after a crash.
- Command palette (`Ctrl+K`) and a light theme.
- Windows installer with `.bdraw` file association; AUR metadata.
- File format version 2; version 1 files still open.

## v1.0.0

First release.

- Rectangle, ellipse, polygon, 2-point line, Bézier pen, freehand and text tools.
- Pick tool with move, scale, rotate, area selection, nudging and guide dragging.
- Node editing of curves; convert to curves.
- Group, ungroup, stacking order, align, distribute, flip and rotate 90°.
- Weld, trim and intersect.
- Layers: add, delete, rename, hide, lock, reorder, move the selection.
- Rulers, guides, grid and snapping to grid, guides and objects.
- BORBA palette, custom colours with alpha, outline width, opacity.
- Native `.bdraw` format, SVG import, SVG, PNG and PDF export, clipboard with SVG paste.
- Undo and redo of every command.
- Interface in Brazilian Portuguese and English; Arch Linux and Windows builds.
