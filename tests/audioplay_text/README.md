# BBC audioplay editing

The QtTest target builds a synthetic scene with 80 two-column dialogues. It
exercises the audioplay editor in paged and continuous modes, inserting in the
middle and at the end of the scene.

The test counts document changes instead of relying on machine-specific timing.
Enter must insert both cells and their separators in a single change. The test
also checks the cursor, numbering, speaker and dialogue input, serialized
columns, undo, redo and splitting a line.

The legacy document tests cover missing table ends, selection across cells,
pasting a truncated fragment, applying a remote patch and reopening the result.
Only complete, explicitly marked character/dialogue pairs qualify for automatic
repair. The multi-paragraph case checks that the original model is preserved
and that subsequent dialogue tables remain separate in the editor.

Build corelib and the audioplay text plugin first. On Linux, run these commands
from the repository root with Qt available.

```sh
mkdir -p work/audioplay-tests
cd work/audioplay-tests
qmake ../../tests/audioplay_text/audioplay_text.pro
make -j2
LD_LIBRARY_PATH="../../src/_build:../../src/_build/libs:../../src/_build/plugins${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    QT_QPA_PLATFORM=offscreen ./tst_audioplay_text
```
