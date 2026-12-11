//! case: s2_7_9726
//! doc: spec
//! section: 2.7
//! title: a nested type named like the module is found before the module qualifier
//! rule: If `A` resolves to a *type*, the rest of the chain resolves against that type's members
//! cites: 2.7
//! expect: run
//! output: 4
//! notes: Harvested from rev-m93-ff1 (nested_type; #10625 and #10626 shapes excluded). Rule 1 resolves the
//!   head `ModX` as a bare name first, so the binding is found and the module-qualifier match of rule
//!   2 is never consulted.
module ModX;
// trace: No local `ModX`; the enclosing type's nested type `ModX` (last in rank at a chain head, but the module has no declaration, import or alias of that name, so it is the first found) is a type, so `F()` resolves against its members: 4.
public record Pt(X: int, Y: int);
public class Program
  public class ModX
    public static method F(): int => 4;
  end ModX;
  public static method Main(): int
    Console.WriteLine(ModX.F().ToString());
    return 0;
  end Main;
end Program;
