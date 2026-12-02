//! case: s22_6_9926
//! doc: spec
//! section: 22.6
//! title: an int-first positional call selects the overload whose parameter order fits
//! rule: Applicability over the (substituted) signatures: parameter types under the implicit conversions
//! cites: 22.6, 27.3
//! expect: run
//! output: 106
//! issue: 10059
//! notes: Harvested by R44 h09 from the c26b review probe; verdict traced from the cited sentence.
module Conf;
// trace: Ov3(5, lambda(v) => v + 1): candidate 2 (f: (string) -> int, x: string) is inapplicable, 5 is no function; candidate 1 (x: int, f: (int) -> int) is applicable; f(5) = 6, + 100 = 106.

public class K
  public static method Ov3(x: int, f: (int) -> int): int
    return f(x) + 100;
  end Ov3;
  public static method Ov3(f: (string) -> int, x: string): int
    return f(x) + 200;
  end Ov3;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine(K.Ov3(5, lambda(v) => v + 1).ToString());
    return 0;
  end Main;
end Program;
