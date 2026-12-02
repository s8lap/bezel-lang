//! case: s14_5_9995
//! doc: spec
//! section: 14.5
//! title: the receiver-bound block parameter types the lambda parameters
//! rule: the resulting substitution is in force while the method-level parameters are inferred below.
//! cites: 14.5, 26.5
//! expect: run
//! output: 6
//!   11
//! issue: 10074
//! notes: Harvested from the rev-c47 (#10074) review (probe row3). Spec-decided; verdict traced from 14.5 v0.361, not from a compiler run. Rejecting twins: s14_5_9991, s14_5_9992.
module Conf;
// trace: xs: Array<int> binds E := int. Fold: seed 0 binds R := int, the lambda (a, e) => a + e is int, and the fold over 1, 2, 3 is 6. Two: u := 10 binds U := int, the lambda (e, u) => e + u is int, and f(this[0], 10) = 1 + 10 = 11.
extension Array<E>
  public method Fold<R>(seed: R, f: (R, E) -> R): R
    var acc := seed;
    for var e in this do
      acc := f(acc, e);
    end;
    return acc;
  end Fold;
  public method Two<U, R>(u: U, f: (E, U) -> R): R
    return f(this[0], u);
  end Two;
end;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3];
    Console.WriteLine(xs.Fold(0, lambda(a, e) => a + e).ToString());
    Console.WriteLine(xs.Two(10, lambda(e, u) => e + u).ToString());
  end Main;
end Program;
