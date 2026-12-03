//! case: s21_1_5303
//! doc: spec
//! section: 21.1
//! title: a const record local returned with a borrowed function on one path and a fresh one on the other
//! rule: The initializer of a runtime `const` must not be an owned production
//!   (§28.3): the binding never takes a disposal obligation and never holds an
//!   affine (consumable) value.
//! cites: 28.9
//! expect: run
//! output: 19999
//! issue: 9543
//! notes: k > 100 (k = 101..199, 99 iterations) returns h.cb = k + 1, otherwise k:
//!   19900 + 99 = 19999.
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
    if k > 100 then return r with (f := h.cb); end if;
    return r with (f := lambda() => k);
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
