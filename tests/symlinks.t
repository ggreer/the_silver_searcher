Setup:

  $ . $TESTDIR/setup.sh
  $ mkdir -p sub
  $ printf 'needle\n' > sub/file.txt
  $ ln -s sub/file.txt link_to_file
  $ ln -s sub link_to_dir

Do not follow symlinks by default. Only find the file:

  $ ag needle .
  sub/file.txt:1:needle

Follow symlinks with -f. Print matches for file, symlinked file, & file in symlinked dir:

  $ ag -f needle .
  link_to_dir/file.txt:1:needle
  link_to_file:1:needle
  sub/file.txt:1:needle

Searching a symlink to a file works with -f:

  $ ag -f needle link_to_file
  1:needle

Searching a symlink to a file works by default:

  $ ag needle link_to_file
  1:needle

Searching a symlinked dir works by default:

  $ ag needle link_to_dir
  link_to_dir/file.txt:1:needle

Cleanup:
  $ rm -rf sub link_to_file link_to_dir
