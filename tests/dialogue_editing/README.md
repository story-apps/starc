# Stage play and comic book dialogue editing

These QtTest cases use the actual editor plugins with two synthetic scenes or
pages. They exercise table and single-column templates, speaker suggestions,
cursor placement, splitting dialogue, comic book numbering and serialized text.
The tests count document changes so they can detect redundant edits without
depending on machine speed.

Build corelib and both text plugins first. Each test executable loads one
plugin because the plugins have key handlers with the same C++ names.
On Linux, run these commands from the repository root with Qt available.

```sh
for plugin in stageplay comic_book; do
    (
        set -e
        mkdir -p "work/test-$plugin"
        cd "work/test-$plugin"
        qmake ../../tests/dialogue_editing/dialogue_editing.pro CONFIG+="$plugin"
        make -j2
        LD_LIBRARY_PATH="../../src/_build:../../src/_build/libs:../../src/_build/plugins${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
            QT_QPA_PLATFORM=offscreen "./tst_${plugin}_dialogue"
    ) || exit 1
done
```
