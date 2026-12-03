//! case: s21_1_5302
//! doc: spec
//! section: 21.1
//! title: a const record copy returned through `with` of a class-owned function stays callable
//! rule: The initializer of a runtime `const` must not be an owned production
//!   (§28.3): the binding never takes a disposal obligation and never holds an
//!   affine (consumable) value.
//! cites: 28.9
//! expect: run
//! output: 20100
//! issue: 9543
//! notes: The `with` replaces f by h.cb, which returns k + 1: sum = 19900 + 200 =
//!   20100.
module Conf;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn, n: int);
record Q(r: R, m: int);
choice Ch A(f: Fn), B; end Ch;
public class Program
  static method Mk(k: int): R
    var h := new H(k);
    const r := new R(lambda() => 0, 1);
    const s := r;
    return s with (f := h.cb);
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
