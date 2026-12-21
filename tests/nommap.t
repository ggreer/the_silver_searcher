Setup:

  $ . $TESTDIR/setup.sh
  $ printf 'foo\nfoobar\n' > f.txt
  $ cp $TESTDIR/is_binary.pdf .

--nommap reads files with read() instead of mmap(), but searches the
same text files:

  $ ag --nommap foo f.txt
  1:foo
  2:foobar

Binary files are still skipped by default with --nommap:

  $ ag --nommap PDF is_binary.pdf
  [1]

  $ ag --nommap -l PDF is_binary.pdf
  [1]

--search-binary reports binary matches with --nommap:

  $ ag --nommap --search-binary PDF is_binary.pdf
  Binary file is_binary.pdf matches.

  $ ag --nommap --search-binary -l PDF is_binary.pdf
  is_binary.pdf

--nommap and --nomultiline together:

  $ printf 'alpha\n\nbeta alpha\n' > g.txt
  $ ag --nommap --nomultiline alpha g.txt
  1:alpha
  3:beta alpha
