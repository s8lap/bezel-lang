//! case: s7_8_6301
//! doc: spec
//! section: 7.8
//! title: a force-unwrap at the chain site is of the non-nullable type
//! rule: `x!` asserts non-nullness. ... The result is the non-nullable form of the expression.
//! cites: 7.8, 31.4, 12.8
//! expect: run
//! stdout: x
//! notes: r49-m72-7233 corpus-candidates/s7_8_6826.bzl.
//!   `m!` is the non-nullable form of the expression, so the chain binds
//!   the non-nullable message parameter; the first line is "x".

module Conf;
public class MyEx: Exception
  public constructor(m: string?) base(m!); end constructor;
end MyEx;
public class Program
  public static method Main()
    var s: string? := "x";
    var ex := new MyEx(s);
    Console.WriteLine(ex.Message);
  end Main;
end Program;
