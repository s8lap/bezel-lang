//! case: s14_5_9305
//! doc: spec
//! section: 14.5
//! title: two callee type parameters bound to the caller's parameters in swapped order infer correctly
//! rule: Conversions get their say afterward, argument by argument, at the §22.6 applicability check
//!   against the substituted signature
//! cites: 14.5, 22.6
//! expect: run
//! output: 3
//! issue: 9956
//! notes: In Flip, f is (B) -> A, so the inner Conv infers its A := B and its B := A (a simultaneous
//!   substitution); with f: (string) -> int the call yields "abc".Length = 3. Harvested from the
//!   #9956 review (rev-m04m05m10, probe p19).
module Conf;

public static class U
  public static method Conv<A, B>(f: (A) -> B, a: A): B
    return f(a);
  end Conv;
  public static method Flip<A, B>(f: (B) -> A, b: B): A
    return U.Conv(f, b);
  end Flip;
end U;

public class Program
  public static method Main()
    var f: (string) -> int := lambda(s) => s.Length;
    Console.WriteLine($"{U.Flip(f, "abc")}");
  end Main;
end Program;
