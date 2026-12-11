//! case: s2_7_9723
//! doc: spec
//! section: 2.7
//! title: a for-loop variable named like the module reads as member access
//! rule: If it resolves to a *value* (a local, field, or property), the chain is member access.
//! cites: 2.7
//! expect: run
//! output: 0
//!   1
//!   2
//! notes: Harvested from rev-m93-ff1 (for_var; #10625 and #10626 shapes excluded). Rule 1 resolves the
//!   head `ModX` as a bare name first, so the binding is found and the module-qualifier match of rule
//!   2 is never consulted.
module ModX;
// trace: The head `ModX` is the loop variable (rule 1, local scope), an int value: `ModX.ToString()` is member access, printing 0, 1, 2 for the range 0..<3.
public record Pt(X: int, Y: int);
public class Program
  public static method Main(): int
    for var ModX in 0..<3 do Console.WriteLine(ModX.ToString()); end for;
    return 0;
  end Main;
end Program;
