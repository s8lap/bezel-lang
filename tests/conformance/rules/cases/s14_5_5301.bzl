//! case: s14_5_5301
//! doc: spec
//! section: 14.5
//! title: a collection literal element argument binds no type parameter, so the call is rejected
//! rule: A type parameter that remains unbound — it appears in no self-determined
//!   argument position and no target context supplies it — is a compile error
//!   naming the parameter
//! cites: 14.5, 22.5
//! expect: reject
//! diagnostic: cannot be typed
//! issue: 10049
//! notes: The determinate body `2` binds K := int (§14.5 phase 2), but T is
//!   bound by NOTHING: §14.5 phase 1 — "neither is a collection literal
//!   argument, which has no standalone type (§15.4), and like `null` it
//!   contributes no binding" — so the literal `[1]` at the `xs: Array<T>`
//!   formal binds no type parameter, and the lambda's parameter position `(T)`
//!   is still OPEN at its own turn. §14.5 phase 2: "If a lambda's parameter
//!   positions are still open after this phase, inference fails: annotate the
//!   lambda's parameters or supply explicit type arguments."  The case was
//!   banked `run` — the base ACCEPTED it, because §14.5 phase 3's unbound
//!   check is gated on the callee's DECLARED return type mentioning the
//!   parameter, and `int` mentions neither T nor K — so the case contradicted
//!   its own cited rule. #10632's fix reports the open position, so the
//!   expectation is `reject` now.  The admitted spelling of the same rule —
//!   a TYPED element argument, which binds T — is s14_5_5304.
module M;
import System;
public class G
  public static method F<T, K>(xs: Array<T>, key: (T) -> K): int
    return 0;
  end F;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.F(xs := [1], key := lambda(v) => 2).ToString());
    return 0;
  end Main;
end Program;
