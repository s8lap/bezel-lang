//! case: s2_7_9737
//! doc: spec
//! section: 2.7
//! title: an unknown segment after a dotted own-module qualifier is rejected
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's full
//!   name** (or the current module's). The remainder then resolves against that module's public
//!   declarations
//! cites: 2.7
//! expect: reject
//! diagnostic: Nope
//! notes: Harvested from rev-m93-ff1 ( reject_own_module_dotted_qualifier_unknown_member; #10625 and
//!   #10626 shapes excluded). Accepting twin (checked, not committed): `var c := A.B.Color.Green;`
//!   compiles.
module A.B;
// trace: `A` resolves as no bare name; rule 2 matches the longest dotted prefix `A.B` against the current module; the remainder `Nope.Red` resolves against its declarations, and `Nope` is none: compile error.
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    var c := A.B.Nope.Red;
    return 0;
  end Main;
end Program;
