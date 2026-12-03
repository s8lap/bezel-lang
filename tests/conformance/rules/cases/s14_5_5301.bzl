//! case: s14_5_5301
//! doc: spec
//! section: 14.5
//! title: a call whose lambda body is determinate binds the key type parameter and is admitted
//! rule: A type parameter that remains unbound — it appears in no self-determined
//!   argument position and no target context supplies it — is a compile error
//!   naming the parameter
//! cites: 14.5, 22.5
//! expect: run
//! output: 0
//! issue: 10049
//! notes: Admitting twin of the bare-null lambda rejection: the body `2` binds K :=
//!   int (phase 2). Green on the base and tip.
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
