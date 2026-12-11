//! case: s2_7_9720
//! doc: spec
//! section: 2.7
//! title: a captured local named like the module reads its instance property as member access
//! rule: If it resolves to a *value* (a local, field, or property), the chain is member access.
//! cites: 2.7
//! expect: run
//! output: 2
//! notes: Harvested from rev-m93-ff1 (closure_capture; #10625 and #10626 shapes excluded). Rule 1 resolves
//!   the head `ModX` as a bare name first, so the binding is found and the module-qualifier match of
//!   rule 2 is never consulted.
module ModX;
// trace: In module ModX the head `ModX` of `ModX.Length` inside the lambda is a captured local (rule 1, local scope), a value, so the chain is member access: "zz".Length = 2.
public record Pt(X: int, Y: int);
public class Program
  public static method Main(): int
    var ModX := "zz";
    var f := lambda() => ModX.Length;
    Console.WriteLine(f().ToString());
    return 0;
  end Main;
end Program;
