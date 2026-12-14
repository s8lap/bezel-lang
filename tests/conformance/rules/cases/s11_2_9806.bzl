//! case: s11_2_9806
//! doc: spec
//! section: 11.2
//! title: a class whose generic base declares a surface member with the wrong type is refused at its class
//! rule: spec §11.2 (v0.361): a member matches an interface member when its "parameter types are exactly equal
//!   under the interface's substitution" — and §14.1 (v0.361) fixes the substitution: a base clause naming
//!   `GBase<long>` forms that instantiation, so the inherited member is the one it declares.
//! cites: 11.2, 14.1, 14.2, 2.14
//! expect: reject
//! diagnostic: exactly equal under the interface's substitution
//! issue: 10244
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probe f1_agent_generic_base_mismatch). The
//!   mismatch twin of the base-clause substitution: the generic base declares WriteInt with a `string` where the
//!   surface requires a `long`, so the member the class inherits does not match and the class does not implement
//!   the interface it lists. The compiler refuses this program today, so this is an ordinary green reject row and
//!   #10244 is named as the tracker the shape belongs to. The accepting twin IS s14_2_9801.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members, among them `method WriteInt(value: long);`, and
// MySer lists `GBase<long>` and ISerializer in its inheritance clause. §14.1 makes the base clause an
// instantiation site — "A generic type is instantiated by being **named**, not only by being constructed", and
// the list of sites names "in a base clause or interface list" — so the base the class inherits from is
// GBase<long>, and the member it inherits is
// GBase's WriteInt, which takes a `string`. §11.2's matching rule is exact: a member matches an interface member
// when its "parameter types are exactly equal under the interface's substitution", and rule 1's one permitted
// widening is a nullability widening, which a `string` against a `long` is not. So no member of MySer matches the
// interface's WriteInt, the class does not implement the interface it lists, and §11.2's closing sentence puts the
// error at the implementing class: "A mismatch in any position is a compile error at the implementing class."
// MEASURED on the staging tip (ea8020407): the program is refused at MySer's declaration, the diagnostic reading
// "class `MySer` implements `ISerializer` but does not match the stdlib §2.14 signature (`WriteInt`)". The
// accepting twin — the same program with the base's WriteInt taking its own T, which at GBase<long> is a long — is
// s14_2_9801 and was measured to compile and print `str:ab` / `done`, so the case discriminates on the compile rc.
public class GBase<T>
  public method WriteInt(value: string) Console.WriteLine("int"); end WriteInt;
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
end GBase;
public class MySer: GBase<long>, ISerializer
end MySer;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
