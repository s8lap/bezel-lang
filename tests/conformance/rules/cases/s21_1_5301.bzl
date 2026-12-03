//! case: s21_1_5301
//! doc: spec
//! section: 21.1
//! title: a const record local returned directly or through a const copy stays callable
//! rule: The initializer of a runtime `const` must not be an owned production
//!   (§28.3): the binding never takes a disposal obligation and never holds an
//!   affine (consumable) value.
//! cites: 28.9
//! expect: run
//! output: 19900
//! issue: 9543
//! notes: r.f() returns k on both paths, so the sum over k = 0..199 is 19900. Lane E
//!   const locals (#9543).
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
    const r := new R(lambda() => k, 1);
    if k > 100 then
      const r2 := r;
      return r2;
    end if;
    return r;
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
