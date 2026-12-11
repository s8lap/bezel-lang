//! case: s2_7_9729
//! doc: spec
//! section: 2.7
//! title: a module named Math leaves the always-available Math head to rule 1
//! rule: every other always-available name may be shadowed by local declarations under the normal
//!   name-resolution rules, and stands in those rules where an imported bare name does
//! cites: 2.3, 2.7
//! expect: run
//! output: 4
//! notes: Harvested from rev-m93-ff1 (math_static_call; #10625 and #10626 shapes excluded). A module's own
//!   name is not a declaration of the module: rule 1's bare-name lookup finds the always-available
//!   class, and rule 2 (the module qualifier) is reached only when rule 1 resolves nothing.
module Math;
// trace: Rule 1 resolves `Math` to the always-available class (§2.3): `Math.Sqrt(16.0)` = 4.0, which renders as the shortest round-trip string 4 (stdlib 2.18).
public class Program
  public static method Main(): int
    var x := Math.Sqrt(16.0);
    Console.WriteLine(x.ToString());
    return 0;
  end Main;
end Program;
