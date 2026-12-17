//! case: s16_1_0006
//! doc: spec
//! section: 16.1
//! title: a range literal at a declared Range<int> or Range<char> local is
//!   the range its endpoints give
//! rule: takes its `T` from its **position** where the position supplies an
//!   integer type or `char`: a declared `Range<T>` location (`var r:
//!   Range<long> := 0..10;`, a `Range<T>` field, parameter or return, an
//!   argument at a `Range<T>` parameter) ... The literal is read as a
//!   `Range<T>` when every written endpoint converts to `T` under
//! cites: 16.1
//! expect: run
//! output: 55
//!   5
//! notes: Control for the long/uint/ulong position cases: here the literal
//!   already has the declared element type, so the declaration is admitted
//!   unchanged.
module Conf;

public class Program
  public static method Main()
    var r: Range<int> := 1..10;
    var s: int := 0;
    for var i in r do s := s + i; end for;
    Console.WriteLine(s);
    var c: Range<char> := 'a'..'e';
    var n: int := 0;
    for var ch in c do n := n + 1; end for;
    Console.WriteLine(n);
  end Main;
end Program;
