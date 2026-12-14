//! case: s11_6_9703
//! doc: spec
//! section: 11.6
//! title: a nested type's where clause may not name the enclosing type's type parameter
//! rule: The enclosing type's type parameters are therefore **not in scope** in a nested type's
//!   declaration
//! cites: 11.6, 14.1, 14.2, A.3
//! expect: reject
//! diagnostic: a nested type may not use the enclosing type's type parameters
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe battery2/m11_6_9700_enc). The
//!   accepting twin s11_6_9700 is the same program with the nested type declaring the parameter it uses; s11_6_9701 is
//!   the field site of the same rule.
module Conf;
// trace: The enclosing type's type parameters are not in scope in a nested type's declaration (11.6) — the rule names the
// where clauses among the sites it lists — and `E` is `Outer`'s type parameter, not `Inner`'s: `Inner` declares no type
// parameter of its own, so the `where E: class` clause on it names a parameter that is out of scope there, and the
// reference is a compile error. The accepting twin s11_6_9700 is the same program with `Inner` declaring the parameter
// it uses, so the clause binds its own E and the declaration is well formed. The compiler words this site as an
// unresolved name rather than with the §11.6 diagnostic it uses at the field site (s11_6_9701); the rule requires the
// error to name the rule, so this row's diagnostic is the rule's own wording.
public class Outer<E>
  public class Inner where E: class
    public constructor() end constructor;
  end Inner;
end Outer;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
