//! case: s16_1_0005
//! doc: spec
//! section: 16.1
//! title: a range literal at a declared Range<long> local takes long from
//!   the position and iterates
//! rule: takes its `T` from its **position** where the position supplies an
//!   integer type or `char`: a declared `Range<T>` location (`var r:
//!   Range<long> := 0..10;`, a `Range<T>` field, parameter or return, an
//!   argument at a `Range<T>` parameter) ... The literal is read as a
//!   `Range<T>` when every written endpoint converts to `T` under
//! cites: 16.1, 5.1
//! expect: run
//! stdout: 55
module Conf;

public class Program
  public static method Main()
    var r: Range<long> := 0..10;
    var s: long := 0;
    for var i in r do s := s + i; end for;
    Console.WriteLine(s);
  end Main;
end Program;
