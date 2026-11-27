//! case: s7_5_9965
//! doc: spec
//! section: 7.5
//! title: `?.` on a null receiver yields null, so the coalesced default is called inside the lambda
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 7.7
//! expect: run
//! stdout: 20100
//! notes: Harvested from the #9613 review (r43-r43-rev-m253-9613,
//!   corpus-candidates/a_null_always). A `?.` method reference (`hn?.M`, a bound-method value)
//!   coalesced with a default inside a lambda. Printed total only; the leak-only ASan leg is not
//!   part of the corpus. hn is null, so q is null and (q ?? dflt) is G: i + 1; sum over 0..199 =
//!   19900 + 200 = 20100.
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
      var hn: Hx? := null;
      var q := hn?.M;
      var l := lambda(x: int) => (q ?? dflt)(x);
      sum := sum + l(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;

end Program;
