//! case: s11_2_9805
//! doc: spec
//! section: 11.2
//! title: a generic class that declares the ISerializer surface without its own type parameter is admitted
//! rule: spec §11.2 (v0.361): "The match is judged at the implementing type's declaration with its own type
//!   parameters abstract, never per instantiation" — a member whose type is the class's own T is not a match,
//!   and a member that names no type parameter is.
//! cites: 11.2, 14.2, 2.14
//! expect: run
//! output: str:ab
//!   done
//! notes: The accepting twin of s11_2_9804 — the same generic class with a NON-generic WriteInt(value: long). The
//!   accepting twin OF s11_2_9804.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members, and MySer<T> lists ISerializer in its inheritance
// clause and declares all thirteen with exactly those signatures — none of them naming the class's own type
// parameter T. §11.2 judges the match "at the implementing type's declaration with its own type parameters
// abstract, never per instantiation", and a member whose parameter types are spelled concretely is judged exactly
// as written: "parameter types that are exactly equal under the interface's substitution". So MySer<T> implements
// ISerializer at its declaration, whatever T is bound to, and conforms to it (§14.2 rule 1, the direct arm). The
// receiver is typed ISerializer, so the call reaches the receiver's own WriteString, which prints `str:ab`, and the
// program then prints `done`. MEASURED on the staging tip (ea8020407): the program compiles, runs, and prints
// `str:ab` / `done`. The mutant of the reject row this one twins is the same class with WriteInt's parameter
// spelled `T` (s11_2_9804): that was measured to be refused at the class declaration, so the pair discriminates on
// the compile rc.
public class MySer<T>: ISerializer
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
    var s: ISerializer := new MySer<long>();
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
