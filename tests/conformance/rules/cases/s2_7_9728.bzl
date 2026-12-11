//! case: s2_7_9728
//! doc: spec
//! section: 2.7
//! title: a module named Convert leaves the always-available Convert head to rule 1
//! rule: every other always-available name may be shadowed by local declarations under the normal
//!   name-resolution rules, and stands in those rules where an imported bare name does
//! cites: 2.3, 2.7
//! expect: run
//! output: 42
//! notes: Harvested from rev-m93-ff1 (convert_call; #10625 and #10626 shapes excluded). A module's own
//!   name is not a declaration of the module: rule 1's bare-name lookup finds the always-available
//!   class, and rule 2 (the module qualifier) is reached only when rule 1 resolves nothing.
module Convert;
// trace: Rule 1 resolves `Convert` to the always-available class (§2.3): `Convert.ToInt32("42")` = 42.
public class Program
  public static method Main(): int
    var n := Convert.ToInt32("42");
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
