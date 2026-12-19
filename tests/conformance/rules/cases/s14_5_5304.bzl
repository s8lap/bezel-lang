//! case: s14_5_5304
//! doc: spec
//! section: 14.5
//! title: a typed element argument binds the element type parameter, so the call is admitted
//! rule: A type parameter that remains unbound — it appears in no self-determined
//!   argument position and no target context supplies it — is a compile error
//!   naming the parameter
//! cites: 14.5, 22.5
//! expect: run
//! output: 0
//! issue: 10049
//! notes: The admitted spelling of s14_5_5301: the element argument is a TYPED
//!   local (`arr: Array<int>`), so §14.5 phase 1 binds T := int ("a parameter
//!   type that is a bare type parameter `X` binds `X` to the argument's static
//!   type") and the lambda's parameter position `(T)` is CLOSED at its own
//!   turn; the determinate body `2` binds K := int (§14.5 phase 2), and the
//!   call is admitted.  The same call with a collection literal argument is
//!   rejected (s14_5_5301): a collection literal "has no standalone type
//!   (§15.4)" and "contributes no binding" (§14.5 phase 1).
module M;
import System;
public class G
  public static method F<T, K>(xs: Array<T>, key: (T) -> K): int
    return 0;
  end F;
end G;
public class Program
  public static method Main(): int
    var arr: Array<int> := [1];
    Console.WriteLine(G.F(xs := arr, key := lambda(v) => 2).ToString());
    return 0;
  end Main;
end Program;
