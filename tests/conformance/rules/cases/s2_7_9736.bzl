//! case: s2_7_9736
//! doc: spec
//! section: 2.7
//! title: an unknown member after the own-module qualifier is rejected
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's full
//!   name** (or the current module's). The remainder then resolves against that module's public
//!   declarations
//! cites: 2.7
//! expect: reject
//! diagnostic: Nope
//! notes: Harvested from rev-m93-ff1 ( reject_own_module_qualifier_unknown_member; #10625 and #10626
//!   shapes excluded). Accepting twin (checked, not committed): `var x: ModX.Program? := null;`
//!   compiles.
module ModX;
// trace: `ModX` resolves as no bare name, so rule 2 matches the own module; the remainder `Nope` resolves against the module's public declarations, and there is none: compile error at `Nope`.
public class Program
  public static method Main(): int
    var x := ModX.Nope;
    return 0;
  end Main;
end Program;
