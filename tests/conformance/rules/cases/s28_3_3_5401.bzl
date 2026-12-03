//! case: s28_3_3_5401
//! doc: spec
//! section: 28.3.3
//! title: an Object? local holding a box adopts the first owned assignment and drops it at scope end
//! rule: for an unclassified LHS, of the first classified such assignment, a
//!   runtime-managed RHS deciding nothing and the displaced runtime-managed value
//!   disposed by nothing
//! cites: 8.6, 28.3.10
//! expect: run
//! output: 400
//!   39800
//! issue: 10100
//! notes: `var x: Object? := 3;` is unclassified (a boxed value is runtime-managed); `x
//!   := new Foo(k)` is its first classified assignment, so x adopts it as owned and
//!   auto-drops it at scope end (D + 1); `b` is dropped each iteration (D + 1): 2 * 200 =
//!   400. Work returns k, then n adds b.V = k: 2 * 19900 = 39800.
module PP;
import System;
public class Foo
  public V: int;
  public static D: int := 0;
  public constructor(v: int) V := v; end constructor;
  destructor
    Foo.D := Foo.D + 1;
  end destructor;
end Foo;
public class Program
  public static method Work(b: Foo, k: int): int
    var x: Object? := 3;
    x := new Foo(k);
    return k;
  end Work;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var b := new Foo(k);
      try
        n := n + Work(b, k);
      catch ex: InvalidOperationException =>
        n := n + 1;
      end;
      n := n + b.V;
    end for;
    Console.WriteLine(Foo.D);
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
