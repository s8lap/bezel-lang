//! case: s3_1_0005
//! doc: spec
//! section: 3.1
//! title: a string passed to a generic identity at T = Object is not freed while the result holds it
//! rule: `string`, heap arrays (`Array<T>`, `OwningArray<T>`), and function types are
//!   reference types whose values are already heap-allocated and reach `Object`
//!   directly through the inheritance chain.
//! cites: 14.1, 8.1
//! expect: run
//! stdout: 690
//! issue: 11196
//! notes: issue 11196
module Conf;
import System;
public class Program
  static method F<T>(x: T): T => x;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var a := F<Object>("a" + k.ToString());
      n := n + ((a as string) ?? "").Length;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
