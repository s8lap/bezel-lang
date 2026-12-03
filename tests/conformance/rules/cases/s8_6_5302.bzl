//! case: s8_6_5302
//! doc: spec
//! section: 8.6
//! title: a box stored after capture and a throw after the store leave one reference per box
//! rule: Boxed values are runtime-managed (§28.9).
//! cites: 28.9
//! expect: run
//! output: 200
//! issue: 10160
//! notes: Boom(k + 2000) throws on every iteration (the argument exceeds 1000), the
//!   exception is caught and counted once: 200.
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
    var f := lambda() => o is int;
    o := 4;
    var z := Boom(k + 2000);
    o := 5;
    return 1;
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
