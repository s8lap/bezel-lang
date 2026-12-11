//! case: s2_7_9721
//! doc: spec
//! section: 2.7
//! title: a lambda parameter named like the module reads its instance property as member access
//! rule: If it resolves to a *value* (a local, field, or property), the chain is member access.
//! cites: 2.7
//! expect: run
//! output: 3
//! notes: Harvested from rev-m93-ff1 (lambda_param; #10625 and #10626 shapes excluded). Rule 1 resolves
//!   the head `ModX` as a bare name first, so the binding is found and the module-qualifier match of
//!   rule 2 is never consulted.
module ModX;
// trace: The head `ModX` is the lambda's parameter (rule 1, local scope), a value: member access, "abc".Length = 3.
public record Pt(X: int, Y: int);
public class Program
  public static method Main(): int
    var f := lambda(ModX: string) => ModX.Length;
    Console.WriteLine(f("abc").ToString());
    return 0;
  end Main;
end Program;
