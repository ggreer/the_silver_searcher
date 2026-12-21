Setup:

  $ . $TESTDIR/setup.sh
  $ printf 'one\nfoo two\nthree\nfoo four\nfive\n' > plain.txt
  $ printf 'one\nfoo two\nthree\nfoo four\nfive\n' | gzip -n > plain.txt.gz
  $ printf 'one\nfoo two\nthree\nfoo four\nfive\n' | xz > plain.txt.xz
  $ printf 'one\nfoo two\nthree\nfoo four\nfive\n' > inner.txt
  $ zip -q -X archive.zip inner.txt
  $ rm inner.txt
  $ printf '\037\213garbage-not-gzip' > corrupt.txt.gz

Compressed files are not searched without -z:

  $ ag foo plain.txt.gz
  [1]

  $ ag foo plain.txt.xz
  [1]

-z searches gzip and xz contents, with correct line numbers:

  $ ag -z foo plain.txt.gz
  2:foo two
  4:foo four

  $ ag -z foo plain.txt.xz
  2:foo two
  4:foo four

-z also works with --nommap:

  $ ag -z --nommap foo plain.txt.gz
  2:foo two
  4:foo four

-z --column reports the match column:

  $ ag -z --column foo plain.txt.gz
  2:1:foo two
  4:1:foo four

-z -o prints only the matches:

  $ ag -z -o foo plain.txt.gz
  foo
  foo

-z -l prints the filename once:

  $ ag -z -l foo plain.txt.gz
  plain.txt.gz

-z -c counts matches in the decompressed file:

  $ ag -z -c foo plain.txt.gz
  2

-z -v prints the non-matching lines:

  $ ag -z -v foo plain.txt.gz
  1:one
  3:three
  5:five

-z -B1 and -A1 print context from the decompressed file:

  $ ag -z -B1 foo plain.txt.gz
  1-one
  2:foo two
  3-three
  4:foo four

  $ ag -z -A1 foo plain.txt.gz
  2:foo two
  3-three
  4:foo four
  5-five

-z skips corrupt gzip files without crashing:

  $ ag -z foo corrupt.txt.gz 2>&1 | head -1
  ERR: Found mem/data error while decompressing zlib stream: data error

-z reports unsupported zip archives instead of searching them:

  $ ag -z foo archive.zip 2>&1 | head -1
  ERR: Unsupported compression type: 3

  $ ag -z foo archive.zip > /dev/null 2>&1
  [1]

Compressed and plain files search normally together:

  $ ag -z foo plain.txt.gz plain.txt | sort
  plain.txt.gz:2:foo two
  plain.txt.gz:4:foo four
  plain.txt:2:foo two
  plain.txt:4:foo four
