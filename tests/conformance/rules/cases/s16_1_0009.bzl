//! case: s16_1_0009
//! doc: spec
//! section: 16.1
//! title: int constant endpoints at a declared Range<ulong> local are read
//!   as ulong
//! rule: The literal is read as a `Range<T>` when every written endpoint
//!   converts to `T` under ... a constant by its value, any other endpoint
//!   by the conversion table
//! cites: 16.1, 5.1
//! expect: run
//! stdout: 15
module Conf;

public class Program
  public static method Main()
    var r: Range<ulong> := 0..5;
    var s: ulong := 0;
    for var i in r do s := s + i; end for;
    Console.WriteLine(s);
  end Main;
end Program;
