//! case: s16_1_0013
//! doc: spec
//! section: 16.1
//! title: twin of s16_1_0012: a non-constant int endpoint is read as
//!   Range<int>
//! rule: The literal is read as a `Range<T>` when every written endpoint
//!   converts to `T` under ... a constant by its value, any other endpoint
//!   by the conversion table
//! cites: 16.1, 5.1
//! expect: run
//! stdout: 52
module Conf;

public class Program
  public static method Main()
    var l: int := 3;
    var r: Range<int> := l..10;
    var s: int := 0;
    for var i in r do s := s + i; end for;
    Console.WriteLine(s);
  end Main;
end Program;
