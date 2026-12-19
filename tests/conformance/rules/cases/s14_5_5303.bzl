//! case: s14_5_5303
//! doc: spec
//! section: 14.5
//! title: the reordered spelling is rejected too: the collection literal binds nothing either
//! rule: A type parameter that remains unbound — it appears in no self-determined
//!   argument position and no target context supplies it — is a compile error
//!   naming the parameter
//! cites: 22.5, 14.5
//! expect: reject
//! diagnostic: cannot be typed
//! issue: 10049
//! notes: The reordered spelling is legal (§22.5 binds a named argument to the
//!   formal it names), and the determinate body `2` binds K := int — but the
//!   element argument is still the collection literal `[1]`, and §14.5 phase 1
//!   — "neither is a collection literal argument, which has no standalone type
//!   (§15.4), and like `null` it contributes no binding" — binds no type
//!   parameter from it.  So T is unbound, the lambda's parameter position `(T)`
//!   is still OPEN at its own turn, and §14.5 phase 2 fails ("If a lambda's
//!   parameter positions are still open after this phase, inference fails").
//!   The case was banked `run` (the base accepted it: §14.5 phase 3's unbound
//!   check is gated on the declared return type mentioning the parameter, and
//!   `int` mentions neither T nor K), so the case contradicted its own cited
//!   rule; #10632's fix reports the open position, so the expectation is
//!   `reject` now.  The admitted spelling is s14_5_5304.
module M;
import System;
public class G
  public static method F<T, K>(xs: Array<T>, key: (T) -> K): int
    return 0;
  end F;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.F(key := lambda(v) => 2, xs := [1]).ToString());
    return 0;
  end Main;
end Program;
