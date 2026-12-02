//! case: s22_6_9925
//! doc: spec
//! section: 22.6
//! title: a lambda-first positional call selects the overload whose parameter order fits
//! rule: Applicability over the (substituted) signatures: parameter types under the implicit conversions
//! cites: 22.6, 27.3
//! expect: run
//! output: 204
//! issue: 10059
//! notes: Harvested by R44 h09 from the c26a review probe; verdict traced from the cited sentence.
module Conf;
// trace: Ov3(lambda(v) => v.Length, "abcd"): candidate 1 (x: int, f) is inapplicable, a lambda is no int; candidate 2 (f: (string) -> int, x: string) is applicable, the lambda's v is a string and "abcd" is a string. 4 + 200 = 204.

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
    Console.WriteLine(K.Ov3(lambda(v) => v.Length, "abcd").ToString());
    return 0;
  end Main;
end Program;
