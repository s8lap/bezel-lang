//! case: s7_5_9960
//! doc: spec
//! section: 7.5
//! title: a `?.` method reference coalesced to a default inside a nested lambda called in a loop
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 7.7, 27.6
//! expect: run
//! stdout: 20900
//! notes: Harvested from the #9613 review (r43-r43-rev-m253-9613,
//!   corpus-candidates/d_nested_lambda). A `?.` method reference (`hn?.M`, a bound-method value)
//!   coalesced with a default inside a lambda. Printed total only; the leak-only ASan leg is not
//!   part of the corpus. hn is non-null so q is h.M (i + 5); the lambdas just forward to it: sum
//!   (i+5) over 0..199 = 19900 + 1000 = 20900.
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
      var q := hn?.M;
      var l := lambda(x: int) => (lambda(y: int) => (q ?? dflt)(y))(x);
      sum := sum + l(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;

end Program;
