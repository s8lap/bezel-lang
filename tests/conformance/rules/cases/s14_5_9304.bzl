//! case: s14_5_9304
//! doc: spec
//! section: 14.5
//! title: an explicit and an inferred type argument agree on a function-typed parameter
//! rule: Conversions get their say afterward, argument by argument, at the §22.6 applicability check
//!   against the substituted signature
//! cites: 14.5, 22.6, 27.1.1
//! expect: run
//! output: 2
//!   2
//!   8
//! issue: 9956
//! notes: Ap<int>(f, 1) = 2; the inferred call binds T := int from f's slots and 1, so it is also 2; the
//!   lambda call binds T := int from 4 and doubles it to 8. Harvested from the #9956 review
//!   (rev-m04m05m10, probe p07).
module Conf;

public static class U
  public static method Ap<T>(f: (T) -> T, x: T): T
    return f(x);
  end Ap;
end U;

public class Program
  public static method Main()
    var f: (int) -> int := lambda(x) => x + 1;
    Console.WriteLine($"{U.Ap<int>(f, 1)}");
    Console.WriteLine($"{U.Ap(f, 1)}");
    Console.WriteLine($"{U.Ap(lambda(x) => x * 2, 4)}");
  end Main;
end Program;
