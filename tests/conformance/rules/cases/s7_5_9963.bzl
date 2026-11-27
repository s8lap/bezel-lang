//! case: s7_5_9963
//! doc: spec
//! section: 7.5
//! title: a `?.` method reference captured in one if arm and called directly in the other
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 7.7, 27.6
//! expect: run
//! stdout: 20900
//! notes: Harvested from the #9613 review (r43-r43-rev-m253-9613,
//!   corpus-candidates/o_q_in_branch). A `?.` method reference (`hn?.M`, a bound-method value)
//!   coalesced with a default inside a lambda. Printed total only; the leak-only ASan leg is not
//!   part of the corpus. Both arms compute (q ?? dflt)(i) = i + 5: 20900.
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
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := h;
      if i mod 2 = 0 then
        var q := hn?.M;
        var l := lambda(x: int) => (q ?? dflt)(x);
        sum := sum + l(i);
      else
        var q := hn?.M;
        sum := sum + (q ?? dflt)(i);
      end if;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
