# Temporary draft comparisons

QtTest regressions for the in-memory comparison model and the actual simple-text
editor inside `ProjectView`. Build corelib and the simple-text editor and structure plugins first.

From the repository root, with Qt's qmake and libraries available:

```sh
mkdir -p work/draft-comparison-tests
cd work/draft-comparison-tests
qmake ../../tests/draft_comparison/draft_comparison.pro
make -j2
LD_LIBRARY_PATH="../../src/_build:../../src/_build/libs:../../src/_build/plugins${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    QT_QPA_PLATFORM=offscreen ./tst_draft_comparison
```

The tests check that comparisons do not enter the project's model cache or alter
its structure/source content, show additions and removals in the comments model,
remain read-only after permissions are updated, and restore the original editor's
cursor and scroll position. They also cover Back, replacement by another
comparison, navigation to another document, independent split panes, and deletion
of the temporary editor/model while the outgoing animation is still running.

Saving tests cover the suggested name, entering a different name, and cancellation.
They verify that the comparison becomes the editable working draft with its annotations,
that the previous working text (including pending edits) becomes the next draft, and
that existing drafts keep their order after reopening.

The snapshot test opens historical XML with its own chapter, comment and bookmark.
It uses the actual navigator and editor to check index mapping in both directions,
read-only navigation, restoration of the original cursor, and source document writes.
