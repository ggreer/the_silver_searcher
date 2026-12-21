Setup:

  $ . $TESTDIR/setup.sh
  $ printf 'alpha\n\nbeta alpha\n\nlast alpha' > notrail.txt
  $ printf 'one\ntwo\n' > two.txt
  $ printf 'a\nb\nneedle\nc\nd\n' > ctx.txt

--nomultiline matches each line separately, including a final line
without a trailing newline:

  $ ag --nomultiline alpha notrail.txt
  1:alpha
  3:beta alpha
  5:last alpha

Blank lines between matches are skipped over:

  $ ag --nomultiline --only-matching alpha notrail.txt
  alpha
  alpha
  alpha
  

  $ ag --nomultiline --count alpha notrail.txt
  3

Anchors apply per line:

  $ ag --nomultiline '^beta' notrail.txt
  3:beta alpha

Patterns containing \n do not match across lines:

  $ ag --nomultiline 'one\ntwo' two.txt
  [1]

  $ ag --multiline 'one\ntwo' two.txt
  1:one
  2:two

Context lines are found per line:

  $ ag --nomultiline -C1 needle ctx.txt
  2-b
  3:needle
  4-c

  $ ag --nomultiline -B1 needle ctx.txt
  2-b
  3:needle

Empty matches still print every line:

  $ printf 'foo\nfoobar\n' > empty.txt
  $ ag --nomultiline 'x*' empty.txt
  1:foo
  2:foobar
