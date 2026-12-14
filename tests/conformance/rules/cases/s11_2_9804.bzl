//! case: s11_2_9804
//! doc: spec
//! section: 11.2
//! title: a class whose own type parameter stands in a surface position is refused at its declaration
//! rule: spec §11.2 (v0.361): "The match is judged at the implementing type's declaration with its own type
//!   parameters abstract, never per instantiation: on `class BoxM<T>: IRecM`, `property Rec: T` does not match
//!   `Rec: int`, though the two would coincide at `BoxM<int>`".
//! cites: 11.2, 14.2, 2.14
//! expect: reject
//! diagnostic: with its own type parameters abstract
//! issue: 10244
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probe g2_own_typeparam). The over-refusal
//!   mirror of the #10244 stack: a class that puts its OWN type parameter where the surface requires `long` does
//!   not implement the interface, and the compiler must keep refusing it — the §11.2 sentence the row cites is the
//!   spec's own example. The compiler refuses this program today, so this is an ordinary green reject row and
//!   #10244 is named as the tracker the shape belongs to. The accepting twin IS s11_2_9805.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members, among them `method WriteInt(value: long);`, and
// MySer<T> lists ISerializer in its inheritance clause while declaring WriteInt with a parameter of its OWN type
// parameter T. §11.2 judges the match "at the implementing type's declaration with its own type parameters
// abstract, never per instantiation" — the spec's own example is `class BoxM<T>: IRecM`, whose `property Rec: T`
// does not match `Rec: int` "though the two would coincide at `BoxM<int>`". So MySer<T> does not implement
// ISerializer, whatever T is bound to at an instantiation, and §11.2's closing sentence puts the error at the
// implementing class: "A mismatch in any position is a compile error at the implementing class." MEASURED on the
// staging tip (ea8020407): the program is refused at MySer's declaration, the diagnostic reading "class `MySer`
// implements `ISerializer` but does not match the stdlib §2.14 signature (`WriteInt`)". The accepting twin — the
// same class with a NON-generic WriteInt(value: long) — is s11_2_9805 and was measured to compile and print
// `str:ab` / `done`, so the case discriminates on the compile rc.
public class MySer<T>: ISerializer
  public method WriteInt(value: T) Console.WriteLine("int"); end WriteInt;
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
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
