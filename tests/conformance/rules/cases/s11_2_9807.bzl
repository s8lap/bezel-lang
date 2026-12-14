//! case: s11_2_9807
//! doc: spec
//! section: 11.2
//! title: an implementation may widen an ISerializer parameter from long to long?
//! rule: spec §11.2 (v0.361) rule 1: "An implementation may declare a parameter as `T?` where the interface
//!   requires `T` (the implementation accepts more inputs than the interface promises to pass)".
//! cites: 11.2, 5.1, 2.14
//! expect: run
//! output: int
//!   done
//! notes: The agent-surface twin of the ordinary-interface widening row s11_2_0003: §11.2's nullability widening
//!   applies to the stdlib §2.14 surface as well, and the call through the interface still reaches the widened
//!   member.
module Conf;
// trace: stdlib §2.14 declares `method WriteInt(value: long);` on ISerializer, and MySer lists ISerializer in its
// inheritance clause and declares WriteInt with a `long?` parameter. §11.2 rule 1 permits exactly that: "An
// implementation may declare a parameter as `T?` where the interface requires `T` (the implementation accepts more
// inputs than the interface promises to pass)". The widening is one-way: the reverse — interface `T?`,
// implementation `T` — is rejected, and the corpus carries that direction as s11_2_0004. The call `s.WriteInt(l)`
// passes a `long`, and §5.1's nullable conversions admit it ("For any type `T`, `T` implicitly converts to `T?`"),
// so the call reaches the receiver's own widened WriteInt, which prints `int`, and the program then prints `done`.
// MEASURED on the staging tip (ea8020407): the program compiles, runs, and prints `int` / `done`. The mutant — the
// reverse widening, an interface requiring `long?` with an implementation declaring `long` — was measured to be
// refused at the class declaration, so the case discriminates on the compile rc.
public class MySer: ISerializer
  public method WriteInt(value: long?) Console.WriteLine("int"); end WriteInt;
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
    var l: long := 42;
    s.WriteInt(l);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
