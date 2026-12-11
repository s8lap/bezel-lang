//! case: s2_7_9738
//! doc: spec
//! section: 2.7
//! title: an unknown member of an always-available head named like the module is rejected
//! rule: If `A` resolves to a *type*, the rest of the chain resolves against that type's members
//! cites: 2.7
//! expect: reject
//! diagnostic: Nope
//! notes: Harvested from rev-m93-ff1 ( reject_own_module_named_like_a_builtin_static_class_unknown_member;
//!   #10625 and #10626 shapes excluded). Accepting twin (checked, not committed): `var x :=
//!   Math.Sqrt(4.0);` compiles.
module Math;
// trace: In module Math the head `Math` resolves in rule 1 to the always-available class (§2.3), a type, so the rest of the chain resolves against that type's members; `Math` has no member `Nope`: compile error.
public class Program
  public static method Main(): int
    var x := Math.Nope;
    return 0;
  end Main;
end Program;
