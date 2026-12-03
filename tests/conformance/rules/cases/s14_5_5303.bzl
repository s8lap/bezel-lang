//! case: s14_5_5303
//! doc: spec
//! section: 14.5
//! title: the same reordered named call with a determinate lambda body is admitted
//! rule: A type parameter that remains unbound — it appears in no self-determined
//!   argument position and no target context supplies it — is a compile error
//!   naming the parameter
//! cites: 22.5, 14.5
//! expect: run
//! output: 0
//! issue: 10049
//! notes: Admitting twin: the reordered spelling is legal. Green on the base and
//!   tip.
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
