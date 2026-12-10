# Changelog

## v11

- An update on Windows closes BorbaDraw, installs and opens it again by itself, with the drawing
  as it was, where before it closed and stayed closed. Whoever updates from v10 opens BorbaDraw
  from its shortcut this last time.
- After an update BorbaDraw says how it went: installed, cancelled, another installation
  running, waiting for Windows to restart, or failed, with the installer's code and its log in
  `%APPDATA%\BORBA\BorbaDraw\update\install.log`.
- An update stays in the folder BorbaDraw was installed in, where before a version installed
  outside Program Files came back to the default folder. The update button shows how much of the
  download has arrived.
- After a crash the newest recovery copy that can be read comes back; a copy that cannot be read
  is kept aside as `.damaged` and older copies are offered at the next starts, where before they
  were deleted.
- Save As gives the drawing its new name and puts it in the recent files only once the file is
  written; a recent file that no longer exists is taken off the list, with a message.
- Holding Space and switching windows no longer leaves the left button panning; a tilted wheel or
  a sideways touchpad swipe scrolls the page sideways.
- Paste is off when the clipboard holds nothing it can place and a damaged SVG pasted says so;
  Fit Selection is off with nothing selected.
- The keyboard shortcuts window (F1) lists every shortcut, Bend (G), Measure (M) and Magic Wand
  (W) included. No two entries of a menu share an Alt letter, in English or in Portuguese.

## v10

- The eraser that cuts a shape in two leaves two separate shapes, as the knife does; inside a
  group the pieces stay members of the group.
- The eraser grows with ] and shrinks with [, from 4 to 240 px, and keeps its size for the next
  time.
- In the shape tool, an end dragged onto another open end sticks to it and joins it: the line
  closes on itself, or the two lines become one.
- Ctrl, like Shift, keeps lines, Bézier segments, dimensions, knife cuts and measures in 15°
  steps, keeps a moved selection straight across or down, and keeps a dragged node in line with
  its neighbour.
- A right click with the Pick tool shows what can be done with the selection: cut, copy, paste,
  group, convert to curves, shaping, align, order, flip, rotate, and the bitmap commands for
  pictures; on empty space, undo, paste and select all.
- Help > Check for Updates always answers in a box of its own: already up to date, a newer
  release ready to install, or the update server out of reach.
- The button that shows the tools a short window has no room for is as deep as a tool and drawn
  in Electric Blue, where before it was a thin dark strip.
- The Windows Start menu, desktop and taskbar shortcuts take the BorbaDraw mark from the program
  itself; a shortcut pinned before this version is unpinned and pinned again to show it.

## v9

- An update started from BorbaDraw on Windows replaces the program at once: the installer waits
  for every BorbaDraw to quit, where before Windows could postpone the change to the next
  restart and open the old version again.
- After an update BorbaDraw says which version is running, and says so plainly when the update
  did not finish instead of announcing the old version as installed. Whoever is still on v7
  after updating restarts Windows or installs v9 from the release page.
- Checking for updates when the latest release is running hides the update button and names
  the version running; the button's tooltip shows the version running and the one released.
- Turning automatic checks on looks for a release at once, no check starts while an update
  downloads, and downloaded installers no longer pile up in the temporary folder.

## v8

- The BorbaDraw mark shows on the Windows taskbar and on the desktop and Start menu shortcuts,
  where a blank page stood before; the icon carries sizes from 16 to 256 pixels.
- The eraser rubs out what it crosses, selected or not: open lines lose the stretch it passes
  over, filled shapes lose the area, group members are rubbed one by one, and the pixels of
  imported pictures turn transparent. Every sweep is one step to undo.
- The pen draws gentler curves: a dragged handle reaches half the drag, the curve to the next
  node is previewed before the click, Alt breaks a node, Shift keeps lines and handles to steps
  of 15 degrees, and a click on the end of an open line draws on from it.
- In the Shape tool a segment can be dragged: it bends so the point held follows the pointer,
  turning a straight line into an arc.

## v7

- The Windows installer puts the Qt libraries and the Visual C++ runtime beside BorbaDraw: up to
  v6 it installed the program alone, and Windows refused to start it for lack of `Qt6Gui.dll`.
  Whoever installed v4, v5 or v6 on Windows installs v7 by hand from the release page, since the
  installed program could not open to offer the update.

## v6

- The window opens whole on any screen: maximized on the first start, and maximized again when
  the place it was left in no longer shows whole on a connected screen (a smaller or scaled
  screen, a monitor unplugged). A window left maximized comes back maximized.

## v5

- The Windows installer keeps its text clear of the BORBA banner: the dark block starts past the
  description of the inner pages, and the folder page says in one line where BorbaDraw goes
  instead of a sentence cut in half.
- Release notes start with the changes, without the version repeated above them.

## v4

- Releases: every `vN` tag that passes the whole CI publishes a Windows installer (`.msi` in the
  BORBA look, inside a `.zip` to download and extract) and the Arch package (`pacman -U`).
- Updates from inside BorbaDraw: when a newer release is out and the computer is online, an
  "Update to vN" button appears in the menu bar. One click downloads the package, checks its
  published SHA-256, keeps the drawing (unsaved work included), installs it and opens BorbaDraw
  again with the drawing as it was. `Help` can check by hand or turn the automatic check off.
- Trace an area (`Ctrl+Alt+T`) or a free area (`Ctrl+Alt+L`): only the part of a picture inside
  the area is traced and laid over it; the picture stays for the next part.
- The shape tool on traced outlines is fluid again: nodes and handles are read without copying
  the outline and drawn as stamps (20 000 nodes: 2.6 s to 12 ms per frame).
- Panning slides the painted drawing (22.9 ms to 1.6 ms per step) and the wheel zoom scales it
  until the wheel stops (18.2 ms to 1.0 ms per notch), then paints it sharp once.
- The selection box comes from the shape index (everything selected: 14.6 ms to 0.03 ms), a
  guide drags alone over the drawing (66 ms to 0.9 ms per move), typing into a text keeps the
  painted drawing (73 ms to 0.55 ms per key) and snap targets are gathered once per drag.
- Duplicating, pasting and tracing thousands of pieces no longer cost the square of the drawing
  (duplicating 8 400 pieces: 583 ms to 23 ms).
- Ctrl+S saves in the background: the window is no longer held while the file is written.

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
