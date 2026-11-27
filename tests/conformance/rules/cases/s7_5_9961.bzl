//! case: s7_5_9961
//! doc: spec
//! section: 7.5
//! title: a `?.` method reference passed through a lambda argument to a function-typed parameter
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 7.7, 27.6
//! expect: run
//! stdout: 20900
//! notes: Harvested from the #9613 review (r43-r43-rev-m253-9613,
//!   corpus-candidates/i_arg_lambda). A `?.` method reference (`hn?.M`, a bound-method value)
//!   coalesced with a default inside a lambda. Printed total only; the leak-only ASan leg is not
//!   part of the corpus. Ap(lambda => (q ?? dflt)(x), i) = i + 5: 20900.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
  public constructor() end constructor;
end Hx;
public class Program
  static method G(i: int): int => i + 1;
  static method Ap(f: (int) -> int, v: int): int => f(v);
  public static method Main(): int
    var sum := 0;
    var dflt: (int) -> int := G;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := h;
      var q := hn?.M;
      sum := sum + Ap(lambda(x: int) => (q ?? dflt)(x), i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;

end Program;
