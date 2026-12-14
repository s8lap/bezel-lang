//! case: s11_2_9808
//! doc: spec
//! section: 11.2
//! title: an agent-surface base that declares both forms of a member implements the exact one
//! rule: spec §11.2 (v0.361): a member matches an interface member when its "parameter types are exactly equal
//!   under the interface's substitution" — rule 1's nullability widening is the one exception, and §12.1 (v0.361)
//!   states the tie-break it yields: where a signature matches one member "exactly and others only through the
//!   `T`-to-`T?` widening", it matches "the exact one alone".
//! cites: 11.2, 12.1, 22.6, 14.2, 2.14
//! expect: run
//! output: vbase-narrow
//!   vbase-str:ab
//!   done
//! notes: The widen-order control the #10244 review found missing (F-A): the base declares BOTH forms of the
//!   member, the WIDE one first, and the exact form is the implementation. A widen control is green on the base —
//!   the base admitted the shape and ran it, picking the other body — so under CLAUDE.md it cannot be a gtest row
//!   and belongs in the corpus. Its ordinary-interface twin is s11_2_9810.
module Conf;
// trace: stdlib §2.14 declares `method WriteInt(value: long);` on ISerializer. VBase declares that member TWICE —
// a virtual WriteInt(value: long?) printing `vbase-wide` and a virtual WriteInt(value: long) printing
// `vbase-narrow` — and SubV lists VBase and ISerializer in its inheritance clause, declaring no member of its own.
// §11.2's matching rule is exact: a member matches an interface member when its "parameter types are exactly equal
// under the interface's substitution", so VBase's WriteInt(value: long) is the member that matches the interface's
// WriteInt(value: long); the widened WriteInt(value: long?) is admissible only under rule 1's nullability
// widening, and where a signature matches one member exactly and others only through that widening it matches the
// exact one alone — §12.1 states the tie-break for the parallel override case and cites §22.6's ranking, "as §22.6
// ranks an exact argument over a converting one". So the surface binds to the exact declaration, whatever the
// declaration order, and the call `s.WriteInt(5)` reaches VBase's narrow WriteInt, which prints `vbase-narrow`;
// the inherited WriteString prints `vbase-str:ab`, and the program then prints `done`. MEASURED on the staging tip
// (ea8020407): the program compiles, runs, and prints `vbase-narrow` / `vbase-str:ab` / `done`. The mutant — the
// same base with the exact form REMOVED, so only the widened member remains — was measured to print
// `vbase-wide` / `vbase-str:ab` / `done`, so the case discriminates on the printed stdout.
public class VBase
  public virtual method WriteInt(value: long?) Console.WriteLine("vbase-wide"); end WriteInt;
  public virtual method WriteInt(value: long) Console.WriteLine("vbase-narrow"); end WriteInt;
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
