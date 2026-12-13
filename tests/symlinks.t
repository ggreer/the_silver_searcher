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

  $ ag -f needle . > .matches
  $ sort .matches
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

Broken symlinks can match in file name search:

  $ mkdir dangling
  $ ln -s missing dangling/broken
  $ printf 'needle\n' > dangling/file.txt
  $ ln -s file.txt/missing dangling/blocked
  $ ag -g 'broken$' dangling
  [1]
  $ ag -f -g 'broken$' dangling
  dangling/broken
  $ ag -f --one-device -g 'blocked$' dangling
  dangling/blocked

Ignore rules skip broken symlinks without any warnings/errors:

  $ ag -f --ignore broken --ignore blocked needle dangling
  dangling/file.txt:1:needle

Bound loop tests even on systems without the timeout utility. The alarm
survives exec, so Cram sees ag's exit status.

  $ timed_ag() {
  >   python3 -c 'import os, signal, sys
  > signal.alarm(30)
  > os.execv(sys.argv[1], sys.argv[1:])' \
  >     "$TESTDIR/../ag" --noaffinity --nocolor --workers=1 --parallel "$@"
  > }

Two symlinks pointing to each other are both skipped:

  $ mkdir loops
  $ ln -s loop2 loops/loop1
  $ ln -s loop1 loops/loop2
  $ timed_ag -f needle loops 2> err.log
  [1]
  $ sort err.log
  ERR: Skipping loop1: Error classifying file type.
  ERR: Skipping loop2: Error classifying file type.
  $ timed_ag --stats -f needle loops > stats.log 2> err.log
  [1]
  $ head -n 1 stats.log
  0 matches

A self-referential symlink doesn't hang or loop forever:

  $ ln -s self loops/self
  $ timed_ag -f needle loops 2> err.log
  [1]
  $ sort err.log
  ERR: Skipping loop1: Error classifying file type.
  ERR: Skipping loop2: Error classifying file type.
  ERR: Skipping self: Error classifying file type.
  $ timed_ag -f -g 'self$' loops 2> err.log
  [1]
  $ sort err.log
  ERR: Skipping loop1: Error classifying file type.
  ERR: Skipping loop2: Error classifying file type.
  ERR: Skipping self: Error classifying file type.

Explicitly searching a symlink loop doesn't hang:

  $ timed_ag -f needle loops/loop1 2> err.log
  [1]
  $ sort err.log
  ERR: Error opening directory loops/loop1: * (glob)
  ERR: Error stat()ing: loops/loop1

A symlinked dir containing a loop is still searched normally:

  $ printf 'needle\n' > loops/real.txt
  $ ln -s loops link_to_loops
  $ timed_ag -f needle link_to_loops 2> err.log
  link_to_loops/real.txt:1:needle
  $ sort err.log
  ERR: Skipping loop1: Error classifying file type.
  ERR: Skipping loop2: Error classifying file type.
  ERR: Skipping self: Error classifying file type.

A link back to the directory being searched is detected before revisiting its files:

  $ mkdir recursive
  $ printf 'needle\n' > recursive/real.txt
  $ ln -s . recursive/back
  $ timed_ag -f needle recursive 2> err.log
  recursive/real.txt:1:needle
  $ cat err.log
  ERR: Recursive directory loop: recursive/back

Cleanup:
  $ rm -rf sub link_to_file link_to_dir dangling loops link_to_loops recursive .matches err.log stats.log
