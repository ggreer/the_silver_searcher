Match at the first and last offsets of a 32-byte block, across blocks,
and at the end of the line. Check both file access modes.

  $ . $TESTDIR/setup.sh
  $ printf 'abc%28sAbCabc%31saBc\n' '' '' > sample
  $ ag -i -o -F abc sample
  abc
  AbC
  abc
  aBc
  $ ag -s -o -F --mmap abc sample
  abc
  abc
  $ ag -i -o -F --nommap abc sample
  abc
  AbC
  abc
  aBc

Case folding must leave punctuation alone, even for the first and last byte.

  $ printf '[ab] {AB} %50s[AB]\n' '' > sample
  $ ag -i -o -F '[ab]' sample
  [ab]
  [AB]

Reject a partial word and find the last match in a short buffer.

  $ printf 'abcx ABC abc\n' > sample
  $ ag -s -w -o -F abc sample
  abc
  $ ag -i -w -o -F abc sample
  ABC
  abc

Patterns longer than 32 bytes use the fallback even in a large buffer.

  $ pattern=abcdefghijklmnopqrstuvwxyz0123456
  $ printf 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456 %s\n' "$pattern" > sample
  $ ag -s -o -F "$pattern" sample
  abcdefghijklmnopqrstuvwxyz0123456
  $ ag -i -o -F "$pattern" sample
  ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456
  abcdefghijklmnopqrstuvwxyz0123456

The final candidate at each side of the read buffer limit is searchable.
The next file must not see any leftover bytes.

  $ mkdir files
  $ printf '%262139sfound' '' > files/small
  $ printf '%262140sfound' '' > files/large
  $ printf 'no' > files/short
  $ printf '\000found' > files/binary
  $ ag -s -l found files | sort
  files/large
  files/small
  $ ag -s -l --nommap found files | sort
  files/large
  files/small
