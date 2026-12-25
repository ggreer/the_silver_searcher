Setup:

  $ . $TESTDIR/setup.sh
  $ printf 'Foo\n' >> ./sample
  $ printf 'bar\n' >> ./sample

Smart case by default:

  $ ag foo sample
  1:Foo
  $ ag FOO sample
  [1]
  $ ag 'f.o' sample
  1:Foo
  $ ag Foo sample
  1:Foo
  $ ag 'F.o' sample
  1:Foo

Case sensitive mode:

  $ ag -s foo sample
  [1]
  $ ag -s FOO sample
  [1]
  $ ag -s 'f.o' sample
  [1]
  $ ag -s Foo sample
  1:Foo
  $ ag -s 'F.o' sample
  1:Foo

Case insensitive mode:

  $ ag fOO -i sample
  1:Foo
  $ ag fOO --ignore-case sample
  1:Foo
  $ ag 'f.o' -i sample
  1:Foo

Literal searches preserve high bytes while folding ASCII letters.
Check both a two-byte pattern and a longer one.

  $ printf 'CAF\303\251 and caf\303\251\n' > utf8
  $ ag -iF -c "$(printf '\303\251')" utf8
  2
  $ ag -iF -c "$(printf 'caf\303\251')" utf8
  2
  $ ag -sF -c "$(printf 'caf\303\251')" utf8
  1

Byte 0xff must remain distinct from EOF.

  $ printf '\377AB hello\n' > bytes
  $ ag --search-binary -iFl "$(printf '\377ab')" bytes
  bytes

Case insensitive file regex

  $ ag -i  -g 'Samp.*'
  sample
