//! case: s12_1_9803
//! doc: spec
//! section: 12.1
//! title: an importer overriding an imported virtual base is reached through an ISerializer-typed receiver
//! rule: spec §12.1 (v0.361): "Widening is **monotone down the chain**: an override matches against the
//!   *nearest* overridden declaration" — and "To override a virtual member in a derived class, mark the matching
//!   member `override`".
//! cites: 12.1, 11.2, 14.2, 2.14, 2.8.2
//! expect: run
//! output: subv-int
//!   vbase-str:ab
//!   done
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probes xmod_virtual_base_override_lib/main).
//!   The multi-module form of the dispatch row s12_1_9801: the virtual base lives in another module and the
//!   override is written in the importing one.
module Conf;
import LibV;
// trace: LibV declares VBase, whose virtual WriteInt(value: long) prints `vbase-int` and whose WriteString prints
// `vbase-str:` + its argument, and this file declares SubV: VBase, ISerializer with `public override method
// WriteInt(value: long)` printing `subv-int`. §12.1: "To override a virtual member in a derived class, mark the
// matching member `override`", and the override "matches against the *nearest* overridden declaration" — the derived
// class's member is the one that fills the base's virtual slot, so a call on a receiver of the derived type runs the
// override's body. The receiver here is typed ISerializer, and §11.2's matching rule picks the member of the
// receiver's class that matches the surface's WriteInt(value: long) — which is the override, not the base's own
// declaration. The base crosses the module boundary unchanged: §2.8.2's "No restrictions beyond visibility" —
// "Cross-module use of a public generic is not restricted relative to same-module use" — and a public class's
// members are usable from another module at all (§13.4's levels: `public` is visible everywhere). So `s.WriteInt(5)`
// prints `subv-int`, `s.WriteString("ab")` reaches the base's WriteString and prints `vbase-str:ab`, and the
// program then prints `done`. MEASURED on the staging tip (ea8020407) through the corpus runner, with the whole
// import chain presented: the program compiles, runs, and prints `subv-int` / `vbase-str:ab` / `done`. The mutant —
// the same program with SubV declaring no WriteInt at all, so the base's virtual member is the witness — was
// measured to print `vbase-int` / `vbase-str:ab` / `done`, so the case discriminates on the printed stdout.
public class SubV: VBase, ISerializer
  public override method WriteInt(value: long) Console.WriteLine("subv-int"); end WriteInt;
end SubV;
public class Program
  public static method Main(): int
    var s: ISerializer := new SubV();
    s.WriteInt(5);
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
