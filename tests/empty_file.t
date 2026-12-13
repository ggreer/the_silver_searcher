Setup:

  $ . $TESTDIR/setup.sh
  $ touch empty.txt
  $ printf 'foo' > nonempty.txt

The whole-file match for an empty file is printed on its own line:

  $ ag -a . empty.txt
  1:

  $ ag -a -B1 . empty.txt
  1:

  $ ag -a . empty.txt nonempty.txt
  empty.txt:1:
  nonempty.txt:1:foo

Each output format terminates the empty match with exactly one newline:

  $ ag -a -o . empty.txt > only-matching.out
  $ sed -n l only-matching.out
  $

  $ ag -a --ackmate . empty.txt
  1;0 0:

  $ ag -a --vimgrep . empty.txt
  empty.txt:1:1:

  $ ag -a -c . empty.txt nonempty.txt > /dev/null

Inverted matching on an empty file exits 1 (nothing matched):

  $ ag -a -v . empty.txt nonempty.txt
  [1]

Normal exit codes are unchanged:

  $ ag -a . nonempty.txt > /dev/null

  $ ag -a foo empty.txt > /dev/null
  [1]
