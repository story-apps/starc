# Editor viewport tests

Each QtTest executable links one editor plugin. The tests edit a long section
in paged and continuous modes and check that the decoration pass starts near
the viewport. They cover scene and beat colors, typing, Enter, the order of
screenplay suggestions, parallel dialogue, and inserting a beat after hidden
body paragraphs.

Build corelib and the five editor plugins first. On Linux, run the following
from the repository root with Qt available.

```sh
for editor in simple_text screenplay_text screenplay_treatment novel_text novel_outline; do
    (
        set -e
        mkdir -p "work/test-$editor"
        cd "work/test-$editor"
        qmake ../../tests/editor_viewport/editor_viewport.pro EDITOR="$editor"
        make -j2
        LD_LIBRARY_PATH="../../src/_build:../../src/_build/libs:../../src/_build/plugins${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
            QT_QPA_PLATFORM=offscreen "./tst_$editor"
    ) || exit 1
done
```
