//! case: s7_7_6301
//! doc: spec
//! section: 7.7
//! title: a coalescing at the chain site yields the non-nullable type
//! rule: the result type is `T` when the right operand is non-nullable and `T?` when it is nullable
//! cites: 7.7, 31.4, 12.8
//! expect: run
//! stdout: x
//! notes: r49-m72-7233 corpus-candidates/s7_7_6827.bzl.
//!   `m ?? "x"` over a `string?` left operand and a non-nullable right
//!   operand is `string`, so the chain binds the non-nullable message
//!   parameter; the first line is "x".

module Conf;
public class MyEx: Exception
  public constructor(m: string?) base(m ?? "x"); end constructor;
end MyEx;
public class Program
  public static method Main()
    var s: string? := null;
    var ex := new MyEx(s);
    Console.WriteLine(ex.Message);
  end Main;
end Program;
