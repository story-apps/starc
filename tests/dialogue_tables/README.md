# Two-column text layout

The QtTest target exercises all nine document editors. The simple text editor
also runs with a synopsis model. Screenplay treatments and novel outlines
select visible scene headings with two-column text hidden inside the scenes.
For editors without a split command, the fixture loads existing columns from XML.

The tests run two undo/redo cycles after forward and reverse deletion, cutting
and menu deletion. They capture the model’s actual history patches and compare
the saved XML, paragraph styles, text and table columns at every step and after
reloading. Cases include repeated speakers, document boundaries, plain paragraphs
and undoing an automatic repair of misplaced table boundaries. The repair case
also checks that the preceding edit remains accessible.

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
