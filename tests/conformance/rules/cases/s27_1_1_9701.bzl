//! case: s27_1_1_9701
//! doc: spec
//! section: 27.1.1
//! title: an (out string?) function value is not usable where an (out string) one is expected
//! rule: nor an `(out string?) -> ()` value where `(out string) -> ()` is.
//! cites: 27.1.1, 7.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: Harvested from rev-m122 (cand_s27_1_1_out_string_slot_invariant; #10594). Accepting twin
//!   (checked, not committed): `h` ascribed `(out string?) -> ()`, `x` a `string?`.
module Conf;
// trace: An `out` slot is invariant, whatever its type (§27.1.1): the callee writes the caller's location through it, so its type matches exactly. `(out string?) -> ()` and `(out string) -> ()` differ in the slot type, so the conversion `h := g` is refused. (Were it admitted, the callee would store null into the non-nullable `x`.)
public class Program
  public static method F(out s: string?)
    s := null;
  end F;
  public static method Main()
    var g: (out string?) -> () := F;
    var h: (out string) -> () := g;
    var x: string := "init";
    h(out x);
    Console.WriteLine(x.Length);
  end Main;
end Program;
