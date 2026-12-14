//! case: s11_2_9803
//! doc: spec
//! section: 11.2
//! title: a class that declares the whole ISerializer surface is reached through an interface-typed receiver
//! rule: spec §11.2 (v0.361): "A class implements an interface implicitly: by declaring matching public members".
//! cites: 11.2, 14.2, 2.14
//! expect: run
//! output: str:ab
//!   done
//! notes: The accepting twin of s11_2_9801 and s11_2_9802 — the same class with the surface declared — and the
//!   ordinary-interface form of the #10244 dispatch rule: the call reaches the RECEIVER's own member. The
//!   accepting twin OF s11_2_9801.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members, and MySer lists ISerializer in its inheritance clause
// and declares all thirteen with exactly those signatures, so the class implements the interface (§11.2: "A class
// implements an interface implicitly: by declaring matching public members") and conforms to it (§14.2 rule 1, the
// direct arm). The receiver is typed ISerializer, so the call `s.WriteString("ab")` is a call through the
// interface, and it reaches the receiver's OWN member — the class's WriteString, which prints `str:ab`. The program
// then prints `done`. MEASURED on the staging tip (ea8020407): the program compiles, runs, and prints `str:ab` /
// `done`. The mutant of the two reject rows this one twins is the class with the member missing (s11_2_9801) or
// with WriteInt's parameter spelled `string` (s11_2_9802): each was measured to be refused at the class
// declaration, so the pair discriminates on the compile rc.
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
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
