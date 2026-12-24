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

The fast path requires completed pagination and a one-character length change
within one paragraph, including changes where the editor reformats that paragraph.
A clean top-level table can retain its geometry if its origin stayed fixed.
After the edit, the remaining layout can be reused at a checkpoint with the same
text boundary, vertical position, page bottom and compatible width constraints.
The saved positions are shifted by the edit length. If the geometry does not
converge, layout continues through the remaining pages. Structural edits,
resizing, floating frames and continuous mode use the ordinary layout loop.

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
mode. Inline object measurements detect unnecessary table layout without
depending on machine speed.
