//! case: s28_9_7902
//! doc: spec
//! section: 28.9
//! title: a captured Object? local written in a try body and its catch reads as the catch value in a lambda
//! rule: so a boxed value is an immutable shared reference
//! cites: 28.9, 27.5
//! expect: run
//! stdout: 200
module Conf;

import System;

public class Foo
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
end Foo;

public class Program
  public static method Boom(k: int): int
    if k > 1000 then
      throw new InvalidOperationException("x");
    end if;
    return k;
  end Boom;

  public static method Work(k: int): int
    var o: Object? := 3;
    var f := lambda() => o is int;
    try
      o := k;
      var z := Boom(k + 2000);
    catch ex: InvalidOperationException =>
      o := new Foo(k);
    end;
    var r := 1;
    if f() then
      r := 2;
    end if;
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
