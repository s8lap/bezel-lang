//! case: s3_1_0004
//! doc: spec
//! section: 3.1
//! title: a string through a lambda (T) -> T in a generic method stays alive at T = string
//! rule: `string` — a reference type with content equality and runtime-managed
//!   lifetime.
//! cites: 14.1
//! expect: run
//! stdout: 690
//! issue: 11195
//! notes: issue 11195
module Conf;
import System;
public class Program
  static method Ap<T>(g: (T) -> T, x: T): T => g(x);
  static method F<T>(x: T): T => Ap<T>(lambda(q: T): T => q, x);
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var a := F<string>("a" + k.ToString());
      n := n + a.Length;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
