//! case: s11_2_9802
//! doc: spec
//! section: 11.2
//! title: a class that lists ISerializer and declares a wrong-signature member is refused at its class
//! rule: spec §11.2 (v0.361): a member matches an interface member when its "parameter types are exactly equal
//!   under the interface's substitution" — and "A mismatch in any position is a compile error at the implementing
//!   class".
//! cites: 11.2, 14.2, 2.14
//! expect: reject
//! diagnostic: exactly equal under the interface's substitution
//! issue: 10244
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probe decl_wrongsig). The declaration-site
//!   mismatch the #10244 stack closed: the class declares all thirteen members but WriteInt takes a string where
//!   stdlib §2.14 requires a long, so no member matches the interface's WriteInt and the class does not implement
//!   the interface it lists. The compiler refuses this program today (the declaration-site check came in with
//!   ac7627c97), so this is an ordinary green reject row and #10244 is named as the tracker the shape belongs to.
//!   The accepting twin IS s11_2_9803.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members, among them `method WriteInt(value: long);`, and
// MySer lists ISerializer in its inheritance clause. MySer declares all thirteen members, but its WriteInt takes
// a `string` where the interface requires a `long`. §11.2's matching rule is exact: a member matches an interface
// member when its "parameter types are exactly equal under the interface's substitution" — and rule 1's one
// permitted widening is a nullability widening on a parameter, which a `string` against a `long` is not. So no
// member of MySer matches the interface's WriteInt, the class does not implement the interface it lists (§14.2
// rule 1 gives the same rule its conformance form, and MySer's implementation is neither direct, nor inherited,
// nor compiler-generated), and §11.2's closing sentence puts the error at the implementing class: "A mismatch in
// any position is a compile error at the implementing class." MEASURED on the staging tip (ea8020407): the program
// is refused at MySer's declaration, the diagnostic reading "class `MySer` implements `ISerializer` but does not
// match the stdlib §2.14 signature (`WriteInt`)". The accepting twin — the same class with WriteInt's parameter
// spelled `long` — is s11_2_9803 and was measured to compile and print `str:ab` / `done`, so the case
// discriminates on the compile rc.
public class MySer: ISerializer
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
end MySer;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
