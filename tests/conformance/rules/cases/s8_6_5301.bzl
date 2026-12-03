//! case: s8_6_5301
//! doc: spec
//! section: 8.6
//! title: a box displaced by a class instance and re-boxed is read back as an int through a capturing lambda
//! rule: Boxed values are runtime-managed (§28.9).
//! cites: 28.9
//! expect: run
//! output: 400
//! issue: 10160
//! notes: `o` ends as the boxed 5, so `f()` (`o is int`) is true and Work returns 2
//!   on every iteration: 400. Runtime-managed boxes are released exactly once
//!   (§28.9).
module P;
import System;
import System.Collections.Generic;
public class Foo
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Foo;
public class Program
  public static method Boom(k: int): int
    if k > 1000 then throw new InvalidOperationException("x"); end if;
    return k;
  end Boom;

  public static method Work(k: int): int
    var o: Object? := 3;
    o := new Foo(k);
    o := 4;
    o := new Foo(k + 1);
    o := 5;
    var f := lambda() => o is int;
    var r := 1;
    if f() then r := 2; end if;
    return r;
  end Work;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      try
        n := n + Work(k);
      catch ex: InvalidOperationException =>
        n := n + 1;
      end;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
