//! case: s28_7_5401
//! doc: spec
//! section: 28.7
//! title: an Object? local that adopts an owned instance disposes it when a second owned instance replaces it
//! rule: Assignment to an owned field or owned local disposes the displaced value
//! cites: 28.3.3, 28.3.10
//! expect: run
//! output: 600
//!   39800
//! issue: 10099
//! notes: x is polymorphic-null and adopts the owned `new Foo(k)`; the second `x := new
//!   Foo(k + 1)` disposes the displaced Foo (D + 1) and the last Foo is auto-dropped at
//!   scope end (D + 1); the loop-local `b` is dropped each iteration (D + 1): 3 * 200 =
//!   600. Work returns k, then n adds b.V = k: 2 * 19900 = 39800.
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
    var x: Object? := null;
    x := new Foo(k);
    x := new Foo(k + 1);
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
