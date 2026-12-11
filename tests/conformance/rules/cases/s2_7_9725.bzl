//! case: s2_7_9725
//! doc: spec
//! section: 2.7
//! title: a static field named like the module is found before the module qualifier
//! rule: **Resolve the leftmost segment `A` as a bare name**: local scope, then the enclosing type's
//!   accessible members
//! cites: 2.7
//! expect: run
//! output: 3
//! notes: Harvested from rev-m93-ff1 (static_field; #10625 and #10626 shapes excluded). Rule 1 resolves
//!   the head `ModX` as a bare name first, so the binding is found and the module-qualifier match of
//!   rule 2 is never consulted.
module ModX;
// trace: No local `ModX`, so rule 1 looks at the enclosing type's accessible members: the static field `ModX` (a chain head ranks them last, after module declarations, imports and aliases, none of which is named `ModX`) is found, a value, so `ModX.ToString()` is member access on 3: "3".
public record Pt(X: int, Y: int);
public class Program
  public static ModX: int := 3;
  public static method Main(): int
    Console.WriteLine(ModX.ToString());
    return 0;
  end Main;
end Program;
