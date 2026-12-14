//! case: s12_1_9801
//! doc: spec
//! section: 12.1
//! title: a call through an ISerializer-typed receiver reaches the override's body, not the virtual base's
//! rule: spec §12.1 (v0.361): "Widening is **monotone down the chain**: an override matches against the
//!   *nearest* overridden declaration" — and "To override a virtual member in a derived class, mark the matching
//!   member `override`".
//! cites: 12.1, 11.2, 14.2, 2.14
//! expect: run
//! output: subv-int
//!   vbase-str:ab
//!   done
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probe v2_agent_virtual_override). The
//!   dispatch rule the #10244 fix closed: the surface's witness is the MOST-DERIVED member, so the override's body
//!   runs. Its ordinary-interface twin is s12_1_9802.
module Conf;
// trace: VBase declares a virtual WriteInt(value: long) printing `vbase-int` and the rest of stdlib §2.14's
// surface, and SubV lists VBase and ISerializer in its inheritance clause and declares `public override method
// WriteInt(value: long)` printing `subv-int`. §12.1: "To override a virtual member in a derived class, mark the
// matching member `override`", and the override "matches against the *nearest* overridden declaration" — the
// derived class's member is the one that fills the base's virtual slot, so a call on a receiver of the derived
// type runs the override's body. The receiver here is typed ISerializer, and §11.2's matching rule picks the
// member of the receiver's class that matches the surface's WriteInt(value: long) — which is the override, not
// the base's own declaration. So `s.WriteInt(5)` prints `subv-int`; `s.WriteString("ab")` reaches the base's
// WriteString, which SubV does not override, and prints `vbase-str:ab`; the program then prints `done`. MEASURED
// on the staging tip (ea8020407): the program compiles, runs, and prints `subv-int` / `vbase-str:ab` / `done`. The
// mutant — the same program with SubV declaring no WriteInt at all, so the base's virtual member is the witness —
// was measured to print `vbase-int` / `vbase-str:ab` / `done`, so the case discriminates on the printed stdout.
public class VBase
  public virtual method WriteInt(value: long) Console.WriteLine("vbase-int"); end WriteInt;
  public virtual method WriteUInt(value: ulong) Console.WriteLine("uint"); end WriteUInt;
  public virtual method WriteFloat(value: double) Console.WriteLine("float"); end WriteFloat;
  public virtual method WriteDecimal(value: decimal) Console.WriteLine("dec"); end WriteDecimal;
  public virtual method WriteBool(value: bool) Console.WriteLine("bool"); end WriteBool;
  public virtual method WriteString(value: string) Console.WriteLine("vbase-str:" + value); end WriteString;
  public virtual method WriteChar(value: char) Console.WriteLine("char"); end WriteChar;
  public virtual method WriteNull() Console.WriteLine("null"); end WriteNull;
  public virtual method BeginObject(fieldCount: int) Console.WriteLine("bo"); end BeginObject;
  public virtual method WriteFieldName(name: string) Console.WriteLine("fn"); end WriteFieldName;
  public virtual method EndObject() Console.WriteLine("eo"); end EndObject;
  public virtual method BeginArray(elementCount: int) Console.WriteLine("ba"); end BeginArray;
  public virtual method EndArray() Console.WriteLine("ea"); end EndArray;
end VBase;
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
