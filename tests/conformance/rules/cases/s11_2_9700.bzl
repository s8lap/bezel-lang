//! case: s11_2_9700
//! doc: spec
//! section: 11.2
//! title: a class that declares the whole stdlib ISerializer surface conforms at an ISerializer bound
//! rule: A class implements an interface implicitly: by declaring matching public members
//! cites: 11.2, 14.2, 2.14
//! expect: run
//! stdout: str:ab;
//! notes: Harvested from the #10244 producer (r46-prod-10244-ff2, corpus-candidates/local_full_surface). The shape the
//!   spec decides independently of the #10244 fix: a class that declares every member the interface names conforms to
//!   it. No member is reached through an interface-typed receiver here, so the case does not depend on the fix.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members — WriteInt(long), WriteUInt(ulong), WriteFloat(double),
// WriteDecimal(decimal), WriteBool(bool), WriteString(string), WriteChar(char), WriteNull(), BeginObject(int),
// WriteFieldName(string), EndObject(), BeginArray(int), EndArray() — and MySer declares all thirteen with those exact
// signatures, so the class implements the interface (11.2: a class implements an interface implicitly by declaring
// matching public members) and conforms to it (14.2 rule 1: a class that lists I in its inheritance clause, the
// implementation direct). The bound `where T: ISerializer` admits exactly the substitutions for which T conforms to
// ISerializer, and MySer does, so `Repo<MySer>` is admitted. The program then calls the class's own WriteString, which
// appends `str:ab;` to its Log, so the line is str:ab;. The mutant — the same class with `: ISerializer` dropped from
// its inheritance clause — was measured to be refused at that bound, the diagnostic reading "type argument MySer does not
// satisfy the constraint where T: ISerializer", so the case discriminates: without the listing the class lists no
// interface and does not conform.
public class MySer: ISerializer
  public Log: string := "";
  public method WriteInt(value: long) end WriteInt;
  public method WriteUInt(value: ulong) end WriteUInt;
  public method WriteFloat(value: double) end WriteFloat;
  public method WriteDecimal(value: decimal) end WriteDecimal;
  public method WriteBool(value: bool) end WriteBool;
  public method WriteString(value: string) Log := Log + "str:" + value + ";"; end WriteString;
  public method WriteChar(value: char) end WriteChar;
  public method WriteNull() end WriteNull;
  public method BeginObject(fieldCount: int) end BeginObject;
  public method WriteFieldName(name: string) end WriteFieldName;
  public method EndObject() end EndObject;
  public method BeginArray(elementCount: int) end BeginArray;
  public method EndArray() end EndArray;
end MySer;
public class Repo<T> where T: ISerializer
end Repo;
public class Use
  private _r: Repo<MySer>?;
end Use;
public class Program
  public static method Main(): int
    using var m := new MySer();
    m.WriteString("ab");
    Console.WriteLine(m.Log);
    return 0;
  end Main;
end Program;
