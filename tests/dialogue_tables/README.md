# Two-column text layout

The QtTest target exercises all nine document editors. The simple text editor
also runs with a synopsis model. Screenplay treatments and novel outlines
select visible scene headings with two-column text hidden inside the scenes.
For editors without a split command, the fixture loads existing columns from XML.

The tests run two undo/redo cycles after forward and reverse deletion, cutting
and menu deletion. They capture the model’s actual history patches and compare
the saved XML, paragraph styles, text and table columns at every step and after
reloading. Cases include repeated speakers, document boundaries
and plain paragraphs. A separate model test checks that loading existing
splitters preserves their stored order and adds no history entry.

Build corelib and the text plugins listed in `dialogue_tables.pro` first. On Linux,
run from the repository root with the project's Qt environment active.

```sh
mkdir -p work/dialogue-tables
cd work/dialogue-tables
qmake ../../tests/dialogue_tables/dialogue_tables.pro
make -j2
LD_LIBRARY_PATH="../../src/_build:../../src/_build/plugins${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    QT_QPA_PLATFORM=offscreen ./tst_dialogue_tables
```
