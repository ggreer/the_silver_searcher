Setup:

  $ . $TESTDIR/setup.sh
  $ printf 'blah\n' > ./blah.txt

Feed blah.txt from stdin:

  $ ag 'blah' < ./blah.txt
  blah.txt:1:blah

A matching final line from a pipe is terminated even if its input is not:

  $ printf 'xax' | "$TESTDIR/../ag" --nocolor a | od -An -tx1 | tr -d ' \n'; echo
  7861780a

An existing newline and the newline printed by match-only mode are not doubled:

  $ printf 'xax\n' | "$TESTDIR/../ag" --nocolor a | od -An -tx1 | tr -d ' \n'; echo
  7861780a
  $ printf 'xax' | "$TESTDIR/../ag" --nocolor -o a | od -An -tx1 | tr -d ' \n'; echo
  610a

Width-limited output still ends with a single newline:

  $ printf 'xax' | "$TESTDIR/../ag" --nocolor --width 2 a | wc -l | tr -d ' '
  1
