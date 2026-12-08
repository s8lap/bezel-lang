//! case: s28_9_5804
//! doc: spec
//! section: 28.9
//! title: a function-typed loop variable stored into a field and captured by a lambda keeps its value
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 21.5
//! expect: run
//! output: 71700
//! notes: Odd r: h.cb := f, r += 1, continue; even r: k() = f()+1, h.cb := f, r +=
//!   k(); finally r += h.cb() (the last stored f, n+3). n even: r = n+1,
//!   n+2, 2n+5, 2n+6, final 3n+9; n odd: r = n+1, 2n+3, 2n+4, 3n+8, final
//!   4n+11. Sum: 3*9900+900 over even n plus 4*10000+1100 over odd n =
//!   71700.
module M;
import System;

public class Holder
  public cb: () -> int;
  public constructor() this.cb := lambda() => 0; end constructor;
end Holder;
public class Program
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var h := new Holder();
    var r := 0;
    for var f in fs do
      if r mod 2 = 1 then
        h.cb := f;
        r := r + 1;
        continue;
      end if;
      var k := lambda() => f() + 1;
      h.cb := f;
      r := r + k();
    end for;
    r := r + h.cb();
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
