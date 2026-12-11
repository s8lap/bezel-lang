//! case: s2_7_9727
//! doc: spec
//! section: 2.7
//! title: a module named Console leaves the always-available Console head to rule 1
//! rule: every other always-available name may be shadowed by local declarations under the normal
//!   name-resolution rules, and stands in those rules where an imported bare name does
//! cites: 2.3, 2.7
//! expect: run
//! output: hi
//! notes: Harvested from rev-m93-ff1 (console_call; #10625 and #10626 shapes excluded). A module's own
//!   name is not a declaration of the module: rule 1's bare-name lookup finds the always-available
//!   class, and rule 2 (the module qualifier) is reached only when rule 1 resolves nothing.
module Console;
// trace: Rule 1 resolves the head `Console` as a bare name: no local, no enclosing member, no module declaration, no import; the always-available `Console` stands where an imported bare name does (§2.3), so `Console.WriteLine` is the stdlib call and prints hi.
public class Program
  public static method Main(): int
    Console.WriteLine("hi");
    return 0;
  end Main;
end Program;
