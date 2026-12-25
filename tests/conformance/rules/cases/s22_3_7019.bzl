//! case: s22_3_7019
//! doc: spec
//! section: 22.3
//! title: a function value with a `ref` parameter may not be called with `out`
//! rule: `out` — output parameter. The caller writes `out`.
//!   Function-type compatibility requires modifiers to match exactly; there is no
//!   implicit conversion between modified and unmodified parameter slots (§27.1) —
//!   so the call-site modifier must match the slot's own modifier, in both
//!   directions.
//! cites: 22.3, 27.1
//! expect: reject
//! diagnostic: ref
//! issue: 9984
//! notes: Harvested from the #9984 review's table (row i04). The modifier is
//!   part of the function type, so the `out` marker does not satisfy a `ref`
//!   slot.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(ref x: int) => do x := x + 1; return x; end;
    var a := 7;
    _ := g(out a);
    return 0;
  end Main;
end Program;
