Setup:

  $ . $TESTDIR/setup.sh
  $ mkdir -p sub
  $ printf 'needle\n' > sub/file.txt
  $ mkfifo pipe

Named pipes are never searched. (Searching them will hang indefinitely.):

  $ ag needle .
  sub/file.txt:1:needle

  $ ag -f needle .
  sub/file.txt:1:needle

  $ ag --unrestricted needle .
  sub/file.txt:1:needle

Cleanup:
  $ rm -rf sub pipe
