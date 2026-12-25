Workers inherit ignore rules, including single extensions, negations and
directory-only patterns. Exercise full and partial batches and multiple roots.

  $ . $TESTDIR/setup.sh
  $ mkdir -p first/a/b first/drop second/a
  $ printf '*.tmp\n!keep.tmp\ndrop/\n' > first/.ignore
  $ printf '*.log\n' > first/a/.ignore
  $ printf 'findme\n' > first/drop/lost
  $ printf 'findme\n' > first/a/b/lost.min.tmp
  $ printf 'findme\n' > first/a/b/lost.log
  $ printf 'findme\n' > first/a/b/keep.tmp
  $ printf 'findme\n' > second/a/other.log
  $ i=0; while [ "$i" -lt 35 ]; do printf 'findme\n' > "first/a/b/f$i"; i=$((i+1)); done
  $ ag --workers=4 --stats-only findme first second | head -n 4
  37 matches
  37 files contained matches
  37 files searched
  259 bytes searched
  $ ag --workers=4 findme first second | sort > parallel
  $ ag findme first second | sort > serial
  $ diff serial parallel

A link to a sibling is valid even while that sibling is being searched.
Detect loops only in the current branch.

  $ mkdir -p links/sub
  $ printf 'findme\n' > links/sub/item
  $ ln -s sub links/alias
  $ ln -s .. links/sub/back
  $ ag --workers=4 -f findme links 2> errors | sort
  links/alias/item:1:findme
  links/sub/item:1:findme
  $ sort errors
  ERR: Recursive directory loop: links/alias/back
  ERR: Recursive directory loop: links/sub/back
