//! case: s11_2_9994
//! doc: spec
//! section: 11.2
//! title: a constrained interface generic method is implemented by the by-value overload that omits where
//! rule: Omitting the `where` clauses is the recommended spelling and means exactly
//!   the inherited set
//! cites: 14.2, 22.6
//! expect: run
//! stdout: okTrue okTrue okTrue
//! issue: 11092
//! notes: rv-10932 probes/r2b3_ref_first
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public interface I
  method Put<X>(x: X, y: X): string where X: IEquatable<X>;
end I;
public class A: I
  public method Put<X>(ref x: X, y: X): string => "ref";
  public method Put<Y>(x: Y, y: Y): string => $"ok{x.Equals(y)}";
end A;
public class Program
  public static method Main(): int
    using var b := new A(); var i: I := b; Console.WriteLine($"{i.Put<string>("a", "a")} {i.Put<int>(4, 4)} {b.Put<int>(4, 4)}");
    return 0;
  end Main;
end Program;
