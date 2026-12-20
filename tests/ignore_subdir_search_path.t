Setup:

  $ . $TESTDIR/setup.sh
  $ mkdir -p mydir/sub
  $ printf 'match1\n' > mydir/file1.txt
  $ printf 'match2\n' > mydir/sub/file2.txt
  $ printf 'mydir\n' > mydir/.ignore

Patterns in a directory's ignore file are relative to that directory (#1192):

  $ ag match mydir | sort
  mydir/file1.txt:1:match1
  mydir/sub/file2.txt:1:match2

  $ ag match ./mydir | sort
  mydir/file1.txt:1:match1
  mydir/sub/file2.txt:1:match2

Anchored patterns work the same no matter how the search path is written:

  $ printf '/file1.txt\n' > mydir/.ignore
  $ ag match mydir
  mydir/sub/file2.txt:1:match2

  $ ag match ./mydir
  mydir/sub/file2.txt:1:match2

  $ ag match $(pwd)/mydir
  /.*/mydir/sub/file2.txt:1:match2 (re)

  $ cd mydir
  $ ag match ../mydir
  ../mydir/sub/file2.txt:1:match2
