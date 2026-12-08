//! case: s6_6_5604
//! doc: spec
//! section: 6.6
//! title: ??= assigns a function value to a null nullable field and leaves the
//!   source local callable
//! rule: is not a read-modify-write: `x ??= e` assigns `e` only when `x`'s current
//!   value is null
//! cites: 7.7, 28.9
//! expect: run
//! output: 39800
//! issue: 9543
//! notes: hd.f := null; hd.f ??= g stores Mk(i); hd.f!() = i; g() = i. Per i: 2i;
//!   sum 39800.
module Conf;
import System;
public class Hold
  public f: (() -> int)? := null;
end Hold;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var sum := 0;
    var hd := new Hold();
    for var i in 0 ..< 200 do
      var g := Mk(i); hd.f := null; hd.f ??= g; sum := sum + hd.f!() + g();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
