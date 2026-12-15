Setup:

  $ . $TESTDIR/setup.sh
  $ cp $TESTDIR/long_line.txt .

Print match at the end of a file

  $ ag needle
  long_line.txt:1:...tack haystack haystack haystack needle haystack haystack haystack hays...
