# Character relationship layout

These QtTest cases use the character models and the collaboration patch encoder in
`corelib`. They simulate a viewer opening a layout before all character documents
have arrived, including the movement signal sent when the scene inserts a card.
The tests also cover explicit edits and a remote move to the origin.

Build `corelib` first. From the repository root on Linux, run

```sh
mkdir -p work/characters-layout
cd work/characters-layout
qmake ../../tests/characters_layout/characters_layout.pro
make -j2
./tst_characters_layout
```

The tests run without a display, a Pro plugin or a cloud account.
