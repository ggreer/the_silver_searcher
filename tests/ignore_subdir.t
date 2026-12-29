Setup:

  $ . $TESTDIR/setup.sh
  $ mkdir -p ./a/b/c
  $ printf 'whatever1\n' > ./a/b/c/blah.yml
  $ printf 'whatever2\n' > ./a/b/foo.yml
  $ printf 'a/b/foo.yml\n' > ./.gitignore
# TODO: have this work instead of the above
# $ printf 'a/b/*.yml\n' > ./.gitignore

Ignore foo.yml but not blah.yml:

  $ ag whatever .
  a/b/c/blah.yml:1:whatever1

Dont ignore anything (unrestricted search):

  $ ag -u whatever . | sort
  a/b/c/blah.yml:1:whatever1
  a/b/foo.yml:1:whatever2

A rule matching the search root's name only excludes entries below it (#1561):

  $ mkdir -p root/root
  $ printf 'match\n' > root/file
  $ printf 'match\n' > root/root/file
  $ printf 'root\n' > root/.gitignore
  $ ag match root
  root/file:1:match

Command-line filters still see the supplied directory:

  $ ag --ignore root/file match root
  [1]
  $ ag --ackmate-dir-filter '^root/file$' match root
  [1]

Match slash patterns relative to the ignore file, even through .. (#1536):

  $ printf 'a/b\n/b/foo.yml\n' > a/.gitignore
  $ cd root
  $ ag whatever ../a
  ../a/b/c/blah.yml:1:whatever1
