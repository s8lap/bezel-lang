//! case: s12_1_9802
//! doc: spec
//! section: 12.1
//! title: a call through an ordinary interface reaches the override's body, not the virtual base's
//! rule: spec §12.1 (v0.361): "Widening is **monotone down the chain**: an override matches against the
//!   *nearest* overridden declaration" — and "To override a virtual member in a derived class, mark the matching
//!   member `override`".
//! cites: 12.1, 11.2
//! expect: run
//! output: subv-int
//!   done
//! notes: The ordinary-interface twin of the dispatch row s12_1_9801 — the ordinary path is the reference the agent
//!   path is measured against.
module Conf;
// trace: IFace declares `method WriteInt(value: long);`, VBase declares a virtual WriteInt(value: long) printing
// `vbase-int`, and SubV lists VBase and IFace in its inheritance clause and declares `public override method
// WriteInt(value: long)` printing `subv-int`. §12.1: "To override a virtual member in a derived class, mark the
// matching member `override`", and the override "matches against the *nearest* overridden declaration" — the
// derived class's member is the one that fills the base's virtual slot, so a call on a receiver of the derived
// type runs the override's body. The receiver here is typed IFace, and §11.2's matching rule picks the member of
// the receiver's class that matches the surface's WriteInt(value: long) — which is the override, not the base's
// own declaration. So `s.WriteInt(5)` prints `subv-int`, and the program then prints `done`. MEASURED on the
// staging tip (ea8020407): the program compiles, runs, and prints `subv-int` / `done`. The mutant — the same
// program with SubV declaring no WriteInt at all, so the base's virtual member is the witness — was measured to
// print `vbase-int` / `done`, so the case discriminates on the printed stdout.
public interface IFace
  method WriteInt(value: long);
end IFace;
public class VBase
  public virtual method WriteInt(value: long) Console.WriteLine("vbase-int"); end WriteInt;
end VBase;
public class SubV: VBase, IFace
  public override method WriteInt(value: long) Console.WriteLine("subv-int"); end WriteInt;
end SubV;
public class Program
  public static method Main(): int
    var s: IFace := new SubV();
    s.WriteInt(5);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
