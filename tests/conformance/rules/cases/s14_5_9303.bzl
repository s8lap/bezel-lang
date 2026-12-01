//! case: s14_5_9303
//! doc: spec
//! section: 14.5
//! title: a method group is admitted at a (T) -> T parameter once T is inferred from the other argument
//! rule: Conversions get their say afterward, argument by argument, at the §22.6 applicability check
//!   against the substituted signature
//! cites: 14.5, 22.6, 27.6
//! expect: run
//! output: 5
//! issue: 9956
//! notes: T is inferred as int from 3; the method group Inc converts at (int) -> int, so Twice(3, Inc) =
//!   Inc(Inc(3)) = 5. Harvested from the #9956 review (rev-m04m05m10, probe p02).
module Conf;

public static class U
  public static method Twice<T>(x: T, f: (T) -> T): T
    return f(f(x));
  end Twice;
  public static method Inc(x: int): int
    return x + 1;
  end Inc;
end U;

public class Program
  public static method Main()
    Console.WriteLine($"{U.Twice(3, U.Inc)}");
  end Main;
end Program;
