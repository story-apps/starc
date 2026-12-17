# Hunspell 1.7.6

- Source archive [hunspell-1.7.6.tar.gz](https://github.com/hunspell/hunspell/releases/download/v1.7.6/hunspell-1.7.6.tar.gz)
- SHA-256 `9c650ace31d4d8cc1da925a9507c3de1d50f1a54857af2f72429f517d5d53467`

Starc builds the static library with `hunspell.pro`. Both the library and
its consumers define `HUNSPELL_STATIC`.

For an update, copy the unmodified `.cxx`, `.hxx` and `.h` files from
`src/hunspell` in the release archive, including the generated
`hunversion.h` and `hunvisapi.h`. Refresh the authors and license files
and match the qmake file list to the new release.

After building Starc, build [the spell checker tests](../../../tests/spell_checker/spell_checker.pro)
with the same Qt kit and run `tst_spell_checker` with `corelib` on the library
search path. The tests create their own dictionaries in Qt's test data directory.
