//! case: s16_1_0008
//! doc: spec
//! section: 16.1
//! title: a non-constant int endpoint and a uint endpoint convert to long
//!   at a declared Range<long> local
//! rule: The literal is read as a `Range<T>` when every written endpoint
//!   converts to `T` under ... a constant by its value, any other endpoint
//!   by the conversion table
//! cites: 16.1, 5.1
//! expect: run
//! output: 52
//!   9000000003
module Conf;

public class Program
  public static method Main()
    var a: int := 3;
    var r1: Range<long> := a..10;
    var s1: long := 0;
    for var i in r1 do s1 := s1 + i; end for;
    Console.WriteLine(s1);
    var u: uint := 3000000000;
    var r2: Range<long> := u..3000000002U;
    var s2: long := 0;
    for var i in r2 do s2 := s2 + i; end for;
    Console.WriteLine(s2);
  end Main;
end Program;
