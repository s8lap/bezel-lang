//! case: s2_7_9724
//! doc: spec
//! section: 2.7
//! title: a using variable named like the module reads as member access
//! rule: If it resolves to a *value* (a local, field, or property), the chain is member access.
//! cites: 2.7
//! expect: run
//! output: q
//! notes: Harvested from rev-m93-ff1 (using_var; #10625 and #10626 shapes excluded). Rule 1 resolves the
//!   head `ModX` as a bare name first, so the binding is found and the module-qualifier match of rule
//!   2 is never consulted.
module ModX;
// trace: The head `ModX` is the `using var` local (rule 1, local scope), a value: `ModX.Append("q")` appends, `ModX.ToString()` is "q".
public record Pt(X: int, Y: int);
public class Program
  public static method Main(): int
    using var ModX := new StringBuilder();
    ModX.Append("q");
    Console.WriteLine(ModX.ToString());
    return 0;
  end Main;
end Program;
