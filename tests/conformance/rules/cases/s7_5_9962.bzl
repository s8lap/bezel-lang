//! case: s7_5_9962
//! doc: spec
//! section: 7.5
//! title: a `?.` method reference bound outside the loop is captured by a lambda made inside the loop body
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 7.7, 27.6
//! expect: run
//! stdout: 20900
//! notes: Harvested from the #9613 review (r43-r43-rev-m253-9613,
//!   corpus-candidates/k_q_outside_loop). A `?.` method reference (`hn?.M`, a bound-method value)
//!   coalesced with a default inside a lambda. Printed total only; the leak-only ASan leg is not
//!   part of the corpus. h and q live across the loop: i + 5 each time, 20900.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
  public constructor() end constructor;
end Hx;
public class Program
  static method G(i: int): int => i + 1;
  public static method Main(): int
    var sum := 0;
    var dflt: (int) -> int := G;
    using var h := new Hx();
    var hn: Hx? := h;
    var q := hn?.M;
    for var i in 0 ..< 200 do
      var l := lambda(x: int) => (q ?? dflt)(x);
      sum := sum + l(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
