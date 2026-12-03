//! case: s14_5_5302
//! doc: spec
//! section: 14.5
//! title: a reordered named argument binds the formal it names so a bare-null lambda is judged against it
//! rule: A type parameter that remains unbound — it appears in no self-determined
//!   argument position and no target context supplies it — is a compile error
//!   naming the parameter
//! cites: 14.5, 22.5
//! expect: reject
//! diagnostic: cannot infer the type argument
//! issue: 10049
//! notes: #10049 repro: the same call as the in-order spelling, whose K stays
//!   unbound under 14.5 phase 3. Accepted on the base with no diagnostic;
//!   rejected on the tip.
module M;
import System;
public class G
  public static method F<T, K>(xs: Array<T>, key: (T) -> K): int
    return 0;
  end F;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.F(key := lambda(v) => null, xs := [1]).ToString());
    return 0;
  end Main;
end Program;
