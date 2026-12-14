//! case: s5_1_9801
//! doc: spec
//! section: 5.1
//! title: a long argument is not implicitly convertible to an ISerializer member's ulong parameter
//! rule: spec §5.1 (v0.361): the conversions that "are **never implicit**" include "Between signed and unsigned
//!   types of the same or narrower width".
//! cites: 5.1, 11.2, 2.14
//! expect: reject
//! diagnostic: never implicit
//! issue: 10244
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probe b1_uint_long_iface). The §5.1 refusal at
//!   an AGENT-SURFACE call site: the call goes through an ISerializer-typed receiver, and §5.1 governs the
//!   argument. Its ordinary-interface twin is s5_1_9802.
module Conf;
// trace: stdlib §2.14 declares `method WriteUInt(value: ulong);` on ISerializer, and the program calls it through
// an ISerializer-typed receiver with a `long` argument. §5.1's never-implicit list includes "Between signed and
// unsigned types of the same or narrower width (e.g. `int → uint`, `uint → int`, `short → ushort`)" — `long` and
// `ulong` are the same width, one signed and one unsigned, so no implicit conversion carries the argument to the
// member's parameter. The rule is §5.1's, wherever the call is written: the receiver's static type only decides
// WHICH member the call names, not whether the argument converts. MEASURED on the staging tip (ea8020407): the
// program is refused, the diagnostic reading "the argument `value` to call to `WriteUInt` has a type that is not
// implicitly convertible to the target type (§5.1): between signed and unsigned types of the same or narrower width
// is never implicit". The mutant — the same program with the argument bound as a `ulong` — was measured to compile
// and print `uint` / `done`, so the case discriminates on the compile rc.
public class MySer: ISerializer
  public method WriteInt(value: long) Console.WriteLine("int"); end WriteInt;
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
    var l: long := 5;
    s.WriteUInt(l);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
