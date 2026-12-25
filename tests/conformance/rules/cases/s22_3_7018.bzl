//! case: s22_3_7018
//! doc: spec
//! section: 22.3
//! title: a function value with a plain parameter may not be called with `ref`
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//!   Function-type compatibility requires modifiers to match exactly; there is no
//!   implicit conversion between modified and unmodified parameter slots (§27.1) —
//!   so the call-site modifier must match the slot's own modifier, in both
//!   directions.
//! cites: 22.3, 27.1
//! expect: reject
//! diagnostic: ref
//! issue: 9984
//! notes: Harvested from the #9984 review's table (row i02). The modifier is
//!   part of the function type, and the slots must match exactly, so the
//!   superfluous marker at a plain slot is refused. The accepting twin is
//!   the same value called with a plain argument (the same file with `g(a)`
//!   in place of `g(ref a)`); s22_3_7024 is the twin of s27_1_7023, not of
//!   this case.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(x: int) => x + 1;
    var a := 7;
    Console.WriteLine(g(ref a).ToString());
    return 0;
  end Main;
end Program;
