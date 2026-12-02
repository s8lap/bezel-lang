//! case: s28_3_9914
//! doc: spec
//! section: 28.3
//! title: a borrowed parameter adopted by an unclassified Object? local is never disposed by the local
//! rule: a **borrowed-state** LHS requires a borrow (or `null`) RHS
//! cites: 28.7
//! expect: run
//! output: 5
//!   10
//! issue: 10087
module Conf;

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
  public static method Work(b: Foo): int
    var o: Object? := 3;
    o := b;
    o := null;
    o := b;
    o := 7;
    return b.V;
  end Work;

  public static method Main(): int
    var n := 0;
    for var k in 0..<5 do
      using var b := new Foo(k);
      n := n + Work(b);
    end for;
    Console.WriteLine(Foo.D);
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
