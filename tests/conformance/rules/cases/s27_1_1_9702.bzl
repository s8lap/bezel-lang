//! case: s27_1_1_9702
//! doc: spec
//! section: 27.1.1
//! title: a (ref string?) function value is not usable where a (ref string) one is expected
//! rule: A `ref`, `out` or `out owned` slot is invariant, whatever its type
//! cites: 27.1.1, 7.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: Harvested from rev-m122 (cand_s27_1_1_ref_string_slot_invariant; #10594). The callee would write
//!   null through the ref into the caller's non-nullable string. Accepting twin (checked, not
//!   committed): `h` ascribed `(ref string?) -> ()`, `x` a `string?`.
module Conf;
// trace: A `ref` slot is invariant, whatever its type (§27.1.1): `(ref string?) -> ()` is not usable where `(ref string) -> ()` is expected, so `h := g` is refused.
public class Program
  public static method F(ref s: string?)
    s := null;
  end F;
  public static method Main()
    var g: (ref string?) -> () := F;
    var h: (ref string) -> () := g;
    var x: string := "init";
    h(ref x);
    Console.WriteLine(x.Length);
  end Main;
end Program;
