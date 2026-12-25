//! case: s22_3_7020
//! doc: spec
//! section: 22.3
//! title: a function value with an `out` parameter may not be called with `ref`
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//!   Function-type compatibility requires modifiers to match exactly; there is no
//!   implicit conversion between modified and unmodified parameter slots (§27.1) —
//!   so the call-site modifier must match the slot's own modifier, in both
//!   directions.
//! cites: 22.3, 27.1
//! expect: reject
//! diagnostic: ref
//! issue: 9984
//! notes: Harvested from the #9984 review's table (row i03). The modifier is
//!   part of the function type, so the `ref` marker does not satisfy an `out`
//!   slot.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(out x: int) => do x := 42; end;
    var a := 0;
    g(ref a);
    return 0;
  end Main;
end Program;
