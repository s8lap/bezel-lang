//! case: s14_5_9992
//! doc: spec
//! section: 14.5
//! title: a lambda body that contradicts the extension-block parameter bound from the receiver is rejected
//! rule: the resulting substitution is in force while the method-level parameters are inferred below.
//! cites: 14.5, 26.5
//! expect: reject
//! diagnostic: inferred
//! issue: 10074
//! notes: Harvested from the rev-c47 (#10074) review (probe c_reject_e). Spec-decided; verdict traced from 14.5 v0.361, not from a compiler run. Accepting twin: s14_5_9995 (Two with e + u).
module Conf;
// trace: the receiver Array<int> binds the block parameter E := int, and that substitution is in force for the method-level inference; the lambda parameter e is therefore int and e.Length is an error in the body.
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
    Console.WriteLine(xs.Two(10, lambda(e, u) => e.Length).ToString());
  end Main;
end Program;
