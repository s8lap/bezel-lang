//! case: l2_1_6301
//! doc: stdlib
//! section: 2.1
//! title: Console.WriteLine's declared parameter name binds a named argument
//! rule: public static method WriteLine(value: string);
//!   public static method WriteLine(value: Object);
//! cites: 2.1, 22.5
//! expect: run
//! stdout: x
//! notes: r49-m72-7233 corpus-candidates/l2_1_6882.bzl.
//!   The built-in declares the parameter as `value`, so the named
//!   argument binds it; the first line is "x".

module Conf;
public class Program
  public static method Main()
    Console.WriteLine(value := "x");
  end Main;
end Program;
