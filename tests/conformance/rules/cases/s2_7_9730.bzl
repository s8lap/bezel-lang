//! case: s2_7_9730
//! doc: spec
//! section: 2.7
//! title: a module named Environment leaves the always-available Environment head to rule 1
//! rule: every other always-available name may be shadowed by local declarations under the normal
//!   name-resolution rules, and stands in those rules where an imported bare name does
//! cites: 2.3, 2.7
//! expect: run
//! output: ok
//! notes: Harvested from rev-m93-ff1 (environment_call; #10625 and #10626 shapes excluded). A module's own
//!   name is not a declaration of the module: rule 1's bare-name lookup finds the always-available
//!   class, and rule 2 (the module qualifier) is reached only when rule 1 resolves nothing.
module Environment;
// trace: Rule 1 resolves `Environment` to the always-available class (§2.3): `GetInt` is its stdlib member (an int? that is null for an unset variable and unused here), and the program prints ok.
public class Program
  public static method Main(): int
    var v := Environment.GetInt("BEZEL_CORPUS_NO_SUCH_VARIABLE");
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
