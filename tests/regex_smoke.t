Setup:

  $ . $TESTDIR/setup.sh
  $ printf 'foo\nfoobar\nbar\n' > a.txt
  $ printf 'zzz\n' > b.txt
  $ mkdir -p sub/deep
  $ printf 'foo deep\n' > sub/deep/c.txt
  $ printf 'one\ntwo\n' > ml.txt

Note: setup.sh aliases ag with --parallel, which disables stdin streaming, so
streaming tests use the binary directly.

Regex search finds matches across files:

  $ ag 'fo(o)' . | sort
  a.txt:1:foo
  a.txt:2:foobar
  sub/deep/c.txt:1:foo deep

The -G file search regex limits searching to matching filenames:

  $ ag -G '/(a)\.txt$' 'fo(o)' .
  a.txt:1:foo
  a.txt:2:foobar

-g prints only filenames matching the pattern (no query):

  $ ag -g '(a|c)\.txt$' . | sort
  a.txt
  sub/deep/c.txt

The AckMate directory filter excludes matching paths:

  $ ag --ackmate-dir-filter '(^|/)deep(/|$)' 'fo(o)' .
  a.txt:1:foo
  a.txt:2:foobar

-g and -G cannot be combined:

  $ ag -g '\.txt$' -G 'c\.txt$' foo . 2>&1 | head -1
  ERR: File search regex (-g or -G) already specified.

Multiline regexes match across lines with --multiline:

  $ ag --multiline 'one\ntwo' ml.txt
  1:one
  2:two

Without --multiline, they do not:

  $ ag 'one\ntwo' ml.txt
  [1]

With line-by-line matching, each column is relative to the original line:

  $ printf 'foo and foo\nfoo\n' > columns.txt
  $ ag --no-multiline --only-matching --column 'fo(o)' . | sort | grep '^columns\.txt:'
  columns.txt:1:1:foo
  columns.txt:1:9:foo
  columns.txt:2:1:foo

Empty matches are allowed:

  $ ag 'x*' a.txt
  1:foo
  2:foobar
  3:bar

An empty match advances by one character in UTF-8 mode:

  $ printf '\303\251x\n' > utf8.txt
  $ ag --count '(*UTF)(?=.)' utf8.txt
  2

A matching error does not count as an inverted match:

  $ printf 'valid ASCII prefix \377\n' > invalid.txt
  $ ag --invert-match '(*UTF)missing' invalid.txt
  ERR: invalid.txt: pcre2_match() failed * (glob)
  [1]

Inverted matches skip matching lines:

  $ ag -v foo a.txt
  3:bar

Case-insensitive matching:

  $ ag -i FOO a.txt
  1:foo
  2:foobar

No matches exit with status 1:

  $ ag zzzz a.txt
  [1]

Bad regexes fail with a useful error:

  $ ag '(' a.txt
  ERR: Bad regex! pcre2_compile() failed at position 1: missing closing parenthesis
  If you meant to search for a literal string, run ag with -Q
  [2]

Search matches from stdin when no path is given:

  $ printf 'foo\nbar\n' | "$TESTDIR/../ag" --noaffinity --nocolor --workers=1 'fo(o)'
  foo

Version output reports the jit feature:

  $ ag -V | grep -q Features:
  $ ag -V | grep -q '[+-]jit'
