//! case: s22_3_5602
//! doc: spec
//! section: 22.3
//! title: a generic out parameter overwrites an already-initialized function-typed
//!   local
//! rule: `out` — output parameter. The caller writes `out`. The variable need not
//!   be initialized before the call.
//! cites: 28.9
//! expect: run
//! output: 19900
//! issue: 9543
//! notes: f := Mk(i+1) is initialized before the call; Put2(out f, Mk(i)) stores
//!   Mk(i). f() = i. Sum 19900.
module M;
import System;
public class Box<T>
  public v: T;
  public constructor(x: T) v := x; end constructor;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Put2<T>(out x: T, v: T) var t: T := v; x := t; end Put2;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i + 1); Program.Put2(out f, Mk(i)); sum := sum + f();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
