//! case: s28_3_10_5404
//! doc: spec
//! section: 28.3.10
//! title: a captured Object? local holding a box or an adopted instance disposes only the instance
//! rule: Owned locals and owned parameters that are live when an exception propagates out
//!   of their enclosing block are disposed implicitly during stack unwinding
//! cites: 28.3.3, 28.9
//! expect: run
//! output: 300
//!   29900
//! issue: 10161
//! notes: On even k the loop runs 0 times: o keeps the box 3 (runtime-managed, released
//!   once), nothing is adopted, and D grows only by `b` (+1). On odd k o adopts `new
//!   Foo(...)`, Boom throws and the unwind disposes it (D + 1) plus `b` (+1). D = 100 * 1
//!   + 100 * 2 = 300. n: even k adds k + k (2 * 9900 = 19800), odd k adds 1 + k (100 +
//!   10000 = 10100): 29900.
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
  public static method Boom(k: int): int
    if k > 1000 then throw new InvalidOperationException("x"); end if;
    return k;
  end Boom;
  public static method Work(b: Foo, k: int): int
    var o: Object? := 3;
    var f := lambda() => o is Foo;
    for var i in 0..<(k mod 2) do
      o := new Foo(k + i);
    end for;
    var r := Boom(k);
    if f() then r := r + 1; end if;
    o := null;
    return r;
  end Work;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var b := new Foo(k);
      try
        var kk := k;
        if k mod 2 = 1 then kk := k + 2000; end if;
        n := n + Work(b, kk);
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
