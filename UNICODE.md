# Python string behavior

`py_unicode.h` shares the Python-specific predicates, line boundaries, field formatting and translation rules between NumPy scalars and `collections.UserString`. The mapping, formatting and predicate helpers originated in the BSD-3-Clause Ziran NumPy adapter. The consumer chooses whether a string result is wrapped. Numeric field formatting uses `ziran/python/format.c` and codecs use `ziran/python-codecs`.

The reference is CPython 3.13.5 (PSF license). Ziran text supplies Unicode 15.1 ranges and full case conversions under its [Unicode terms](../text/UNICODE-LICENSE.txt). `py_class_data.h` records the differences between those properties and Python's character tests, plus exceptional title mappings. Its generator checks the folding rule for every Python code point. The saved image requires no host Python or Unicode library.

Run from the SDK checkout with CPython 3.13.5 and clang-format 19.

```sh
python3 modules/python-string/tools/class_differences.py | "${XDG_CACHE_HOME:-$HOME/.cache}/ziran/format-tools/bin/clang-format" --style=file --assume-filename=modules/python-string/py_class_data.h > "$TMPDIR/py_class_data.h"
cmp "$TMPDIR/py_class_data.h" modules/python-string/py_class_data.h
```

The coverage tests compare the public wrappers and NumPy text and bytes methods against CPython and NumPy 2.2.4. These observations exercise specific templates, codecs and options. They do not cover every field grammar, error path or encoding.

## Text wrapping

`TextWrapper` uses `py_translate` for whitespace and the BSD-3-Clause `ziran/python-re` adapter for the simple separator and sentence end patterns. The reference is CPython 3.13.5 `Lib/textwrap.py` under the PSF license. The same rules are visible on the class and can be overridden on a wrapper. The hyphen-aware splitter still scans Unicode code points directly. The byte-oriented regular expression engine does not yet implement the lookaround needed for `wordsep_re`.

## Character names

`py_names.h` supplies CPython 3.13.5 character names to codec error handlers. It shares the Unicode 15.1 version and license used by `ziran/text`. The text module has category and case tables but no character names. The system ICU 76.1 `u_charName` interface requires host data and does not provide the pinned CPython database in a portable image. The generator uses `unicodedata.name` during development only. It embeds the Unicode notice with the data. No CPython or ICU code is linked.

The header computes Hangul syllables, CJK unified ideographs and supplementary variation selectors directly. Other names share prefixes in groups of 32 code points. The generator applies byte pair encoding to these groups and stores the expanded tokens in a single dictionary. Tokens never cross a group boundary, so each lookup reads only the requested group and needs no shared mutable cache. Empty pages and empty groups take no suffix storage. Control aliases and named sequences do not qualify as character names for Python's `namereplace` policy.

Regenerate from the SDK checkout with the same tools as the classification tables.

```sh
python3 modules/python-string/tools/character_names.py | "${XDG_CACHE_HOME:-$HOME/.cache}/ziran/format-tools/bin/clang-format" --style=file --assume-filename=modules/python-string/py_name_data.h > "$TMPDIR/py_name_data.h"
cmp "$TMPDIR/py_name_data.h" modules/python-string/py_name_data.h
```
