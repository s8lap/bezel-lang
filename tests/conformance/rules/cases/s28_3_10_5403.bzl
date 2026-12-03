//! case: s28_3_10_5403
//! doc: spec
//! section: 28.3.10
//! title: a captured Object? local that adopted an owned instance is disposed on unwind
//! rule: Owned locals and owned parameters that are live when an exception propagates out
//!   of their enclosing block are disposed implicitly during stack unwinding
//! cites: 28.3.3, 27.5
//! expect: run
//! output: 400
//!   30000
//! issue: 10161
//! notes: o adopts the owned `new Foo(k)`; the lambda only reads it (a borrow, §28.3
//!   Captured owned bindings). For even k Boom does not throw: f() is true, r = k + 1,
//!   and `o := null` disposes the Foo (D + 1); for odd k Boom throws and the unwind
//!   disposes the Foo (D + 1) and the catch adds 1. `b` adds D + 1 per iteration: 2 * 200
//!   = 400. n: even k adds (k + 1) + k, odd k adds 1 + k: 9900 + 100 + 100 + 19900 =
//!   30000.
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
    var o: Object? := null;
    o := new Foo(k);
    var f := lambda() => o is Foo;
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
