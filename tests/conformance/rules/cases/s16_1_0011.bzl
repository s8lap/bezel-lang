//! case: s16_1_0011
//! doc: spec
//! section: 16.1
//! title: twin of s16_1_0010: a constant endpoint that fits byte is read as
//!   Range<byte>
//! rule: takes its `T` from its **position** where the position supplies an
//!   integer type or `char`: a declared `Range<T>` location (`var r:
//!   Range<long> := 0..10;`, a `Range<T>` field, parameter or return, an
//!   argument at a `Range<T>` parameter) ... The literal is read as a
//!   `Range<T>` when every written endpoint converts to `T` under
//! cites: 16.1, 5.1
//! expect: run
//! stdout: 201
module Conf;

public class Program
  public static method Main()
    var r: Range<byte> := 0..200;
    var n: int := 0;
    for var i in r do n := n + 1; end for;
    Console.WriteLine(n);
  end Main;
end Program;
