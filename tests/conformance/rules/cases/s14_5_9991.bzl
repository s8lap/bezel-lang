//! case: s14_5_9991
//! doc: spec
//! section: 14.5
//! title: a lambda return that disagrees with a return slot already closed by an earlier argument is rejected
//! rule: When the substituted return position contains no free type parameter, the lambda's inferred return type must equal it or implicitly convert to it
//! cites: 14.5, 5.1
//! expect: reject
//! diagnostic: convert
//! issue: 10074
//! notes: Harvested from the rev-c47 (#10074) review (probe b_reject_ret). Spec-decided; verdict traced from 14.5 v0.361, not from a compiler run. Accepting twin: s14_5_9995 (the same Fold with a lambda returning int).
module Conf;
// trace: the seed 0 binds R := int; the lambda's return position (R, E) -> R is then closed at int; the body returns the string "s", which is neither int nor convertible to int, so the candidate is inapplicable and the call has no applicable method.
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
    Console.WriteLine(xs.Fold(0, lambda(a, e) => "s").ToString());
  end Main;
end Program;
