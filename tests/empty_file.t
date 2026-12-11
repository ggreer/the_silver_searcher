Setup:

  $ . $TESTDIR/setup.sh
  $ touch empty.txt
  $ printf 'foo\n' > nonempty.txt

Regression test for a segfault: searching an empty file with a zero-length
query (ag -a . empty.txt) crashed in print_file_matches(), which read
buf[i - 1] with i == buf_len == 0. ag must exit with a normal status,
never a signal.

Searching an empty file with a zero-length query must not crash:

  $ ag -a . empty.txt > /dev/null

  $ ag -a . empty.txt nonempty.txt > /dev/null

  $ ag -a -c . empty.txt nonempty.txt > /dev/null

Inverted matching on an empty file exits 1 (nothing matched):

  $ ag -a -v . empty.txt nonempty.txt
  [1]

Normal exit codes are unchanged:

  $ ag -a . nonempty.txt > /dev/null

  $ ag -a foo empty.txt > /dev/null
  [1]