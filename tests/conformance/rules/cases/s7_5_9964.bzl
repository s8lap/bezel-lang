//! case: s7_5_9964
//! doc: spec
//! section: 7.5
//! title: a `?.` method reference captured in a method that returns early on one path
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 7.7, 27.6
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9613 review (r43-r43-rev-m253-9613,
//!   corpus-candidates/j_method_scope_once_early_return). A `?.` method reference (`hn?.M`, a
//!   bound-method value) coalesced with a default inside a lambda. Printed total only; the
//!   leak-only ASan leg is not part of the corpus. F(h, k, d) with k = i mod 2: k > 0 returns l(1)
//!   = 6; k = 0 returns l(0) + 1 = 5 + 1 = 6: 200*6 = 1200.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
  public constructor() end constructor;
end Hx;
public class Program
  static method G(i: int): int => i + 1;
  static method F(h: Hx, k: int, d: (int) -> int): int
    var hn: Hx? := h;
    var q := hn?.M;
    var l := lambda(x: int) => (q ?? d)(x);
    if k > 0 then return l(k); end if;
    return l(0) + 1;
  end F;
  public static method Main(): int
    var sum := 0;
    var dflt: (int) -> int := G;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      sum := sum + F(h, i mod 2, dflt);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;

end Program;
