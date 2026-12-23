//! case: s28_9_7901
//! doc: spec
//! section: 28.9
//! title: a captured Object? local rewritten with a Foo or a boxed int keeps reading the written value
//! rule: so a boxed value is an immutable shared reference
//! cites: 28.9, 27.5, 12.7
//! expect: run
//! stdout: 266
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

  public static method Pick(k: int, foo: Foo): Object
    if k mod 2 = 0 then
      return foo;
    end if;
    return k;
  end Pick;

  public static method Work(k: int): int
    using var foo := new Foo(k);
    var o: Object? := 3;
    var f := lambda() => o is Foo;
    o := Pick(k, foo);
    var r := 1;
    if f() then
      r := 2;
    end if;
    if k mod 3 = 0 then
      r := Boom(k + 2000);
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
