# Incremental paged text layout

The implementation is derived from [Qt Base v6.8.2](https://github.com/qt/qtbase/tree/v6.8.2/src/gui).
The upstream files are `text/qtextdocumentlayout.cpp`, `text/qtextdocumentlayout_p.h`
and the pen and edge functions in `painting/qcssutil.cpp`. The original copyright
and license identifiers are retained. The Starc adaptations use a separate
namespace and a QAbstractTextDocumentLayout subclass. Qt's internal layout class
does not expose table positioning or the checkpoint loop as extension points.

Build against the private headers matching the Qt libraries, as for PageTextEdit.
When upgrading Qt, compare the upstream sources, especially table sizing,
border painting, line wrapping and inline object metrics. The compatibility
branches target Qt 5.15 and Qt 6. The root frame is traversed through public
iterators since only Qt's own layout can construct them from block indices.
Iterators are cached within a document revision and cleared on every change.

## Scope

PageTextEdit installs this layout on empty BusinessLayer text documents with
the default layout before model initialization. This avoids replaying existing
content through document change notifications. Set
`STARC_DISABLE_INCREMENTAL_LAYOUT=1` before launching Starc to use native Qt.
Qt's QTextDocument::idealWidth() special-cases its own layout class. Use the
layout's `idealWidth` property for the natural width with either implementation.

All editors can reuse completed pagination for a single-character edit within
one paragraph. PageTextEdit also enables dialogue optimizations for audioplay,
stageplay and comic book documents. These handle a paragraph split or join,
inserting or removing a two-cell dialogue with its separators, and local text
and formatting changes such as automatic formatting of the first character.

* A clean, single-row dialogue can move without re-laying out its cells if the
  row and all line breaks fit at the old and new origins. The bounds include
  cell padding, effective margins and the unrounded line break heights.
* If Qt previously moved the whole table onto the next page, the same proposed
  origin and page bottom allow that decision to be repeated. The parent flow
  must advance from the final table position.
* A clean table that needs new page breaks can reuse its measured column
  widths while the wrap mode is unchanged. Edited tables and complex tables
  go through the ordinary column measurement and pagination code when moved.
* A structural edit can shift where new checkpoints are created. Compare the
  old boundaries too, accounting for the change in text length. Reuse the
  remaining pages only when vertical position, page bottom and accumulated
  width constraints are compatible. Otherwise continue through the document.

Page size changes, unfinished pagination, floating frames and continuous mode
bypass these optimizations. Frame iterators are never copied into checkpoints.

## Loading dialogue tables

When loading audioplays, stage plays and comics, Qt must finish an edit block
after each table insertion so the cursor can enter its cells. `DialogueLoad`
keeps those transactions intact and combines the resulting layout requests.
The outermost scope requests a full layout if the document changed. Until
then, cell geometry is unavailable, including for Qt 6 cursor position queries.

## Deferred pagination and screenplay corrections

For small structural edits in paged documents without child frames or floats,
the layout can resume at a checkpoint during idle time. Requests for exact
document size or page count finish the pending work synchronously.

A screenplay page-break pass can change paragraphs many pages apart in one
Qt edit block. During deferred pagination, `PageBreakCorrection` records
unchanged paragraphs for the model, spell checker and layout. The hints expire
when the layout receives the change or the pass ends. The model still updates
positions and insertion anchors. Mixed formats, temporary measurements and
paragraphs that fail validation go through the ordinary update path.

Changed paragraphs beyond the current checkpoint are wrapped immediately at
the frame width. This keeps line metrics available for the next keystroke.
The normal pagination pass places those lines on the appropriate pages.

## Verification

Run the following from the repository root in each Qt environment, using a
separate build directory per Qt version and the corresponding qmake executable.

```sh
mkdir -p build/paged-layout
cd build/paged-layout
qmake ../../tests/paged_layout/paged_layout.pro
make
QT_QPA_PLATFORM=offscreen ./tst_paged_layout
```

The tests compare against a second document using the installed Qt layout.
They cover paragraph and table geometry, line wrapping, hit testing, painting
with a cursor, undo and redo, changing page sizes and switching to continuous
mode. Dialogue cases exercise fixed and percentage widths, negative margins,
local formatting, repeated insertions and complex tables. Inline object measurements detect unnecessary table layout without
depending on machine speed.
