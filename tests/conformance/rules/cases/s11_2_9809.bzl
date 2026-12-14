//! case: s11_2_9809
//! doc: spec
//! section: 11.2
//! title: an agent-surface class that declares both forms of a member implements the exact one
//! rule: spec §11.2 (v0.361): a member matches an interface member when its "parameter types are exactly equal
//!   under the interface's substitution" — rule 1's nullability widening is the one exception, and §12.1 (v0.361)
//!   states the tie-break it yields: where a signature matches one member "exactly and others only through the
//!   `T`-to-`T?` widening", it matches "the exact one alone".
//! cites: 11.2, 12.1, 22.6, 14.2, 2.14
//! expect: run
//! output: narrow
//!   str:ab
//!   done
//! notes: The widen-order control the #10244 review found missing (F-A), in the declaring shape: ONE class
//!   declares both forms, the WIDE one first. Its ordinary-interface twin is s11_2_9811.
module Conf;
// trace: stdlib §2.14 declares `method WriteInt(value: long);` on ISerializer, and MySer lists ISerializer in its
// inheritance clause and declares WriteInt TWICE — a WriteInt(value: long?) printing `wide` and a WriteInt(value:
// long) printing `narrow` — the wide form first. §11.2's matching rule is exact: a member matches an interface
// member when its "parameter types are exactly equal under the interface's substitution", so the
// WriteInt(value: long) is the member that matches the interface's WriteInt(value: long); the widened
// WriteInt(value: long?) is admissible only under rule 1's nullability widening, and where a signature matches one
// member exactly and others only through that widening it matches the exact one alone — §12.1 states the tie-break
// for the parallel override case and cites §22.6's ranking, "as §22.6 ranks an exact argument over a converting
// one". So the surface binds to the exact declaration, whatever the declaration order, and the call `s.WriteInt(5)`
// reaches MySer's narrow WriteInt, which prints `narrow`; the class's WriteString prints `str:ab`, and the program
// then prints `done`. MEASURED on the staging tip (ea8020407): the program compiles, runs, and prints `narrow` /
// `str:ab` / `done`. The mutant — the same class with the exact form REMOVED, so only the widened member remains —
// was measured to print `wide` / `str:ab` / `done`, so the case discriminates on the printed stdout.
public class MySer: ISerializer
  public method WriteInt(value: long?) Console.WriteLine("wide"); end WriteInt;
  public method WriteInt(value: long) Console.WriteLine("narrow"); end WriteInt;
  public method WriteUInt(value: ulong) Console.WriteLine("uint"); end WriteUInt;
  public method WriteFloat(value: double) Console.WriteLine("float"); end WriteFloat;
  public method WriteDecimal(value: decimal) Console.WriteLine("dec"); end WriteDecimal;
  public method WriteBool(value: bool) Console.WriteLine("bool"); end WriteBool;
  public method WriteString(value: string) Console.WriteLine("str:" + value); end WriteString;
  public method WriteChar(value: char) Console.WriteLine("char"); end WriteChar;
  public method WriteNull() Console.WriteLine("null"); end WriteNull;
  public method BeginObject(fieldCount: int) Console.WriteLine("bo"); end BeginObject;
  public method WriteFieldName(name: string) Console.WriteLine("fn"); end WriteFieldName;
  public method EndObject() Console.WriteLine("eo"); end EndObject;
  public method BeginArray(elementCount: int) Console.WriteLine("ba"); end BeginArray;
  public method EndArray() Console.WriteLine("ea"); end EndArray;
end MySer;
public class Program
  public static method Main(): int
    var s: ISerializer := new MySer();
    s.WriteInt(5);
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
