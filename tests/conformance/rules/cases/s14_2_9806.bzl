//! case: s14_2_9806
//! doc: spec
//! section: 14.2
//! title: a record that lists ISerializer and declares a wrong-signature member is refused at its class
//! rule: spec §14.2 (v0.361) rule 2: "T is a record that lists I (or any interface extending I) in its
//!   inheritance clause and declares matching members" — and §11.2 (v0.361): a member matches an interface
//!   member when its "parameter types are exactly equal under the interface's substitution", and "A mismatch in
//!   any position is a compile error at the implementing class".
//! cites: 14.2, 11.2, 9.6, 2.14
//! expect: reject
//! diagnostic: exactly equal under the interface's substitution
//! issue: 10694
//! notes: Harvested from the #10244 review (r46-prod-harvest-10244) and the coordinator's follow-up. The
//!   declaration-site gap, in its RECORD form, with a mismatched member: the compiler admits this program today,
//!   so the row records the spec's verdict and the divergence (#10694). Its accepting twin IS s14_2_9807.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members, among them `method WriteInt(value: long);`, and R
// lists ISerializer in its inheritance clause. R declares all thirteen members, but its WriteInt takes a `string`
// where the interface requires a `long`. §14.2 rule 2 states what a record's conformance to a listed interface
// requires: "T is a record that lists I (or any interface extending I) in its inheritance clause and declares
// matching members" — the record's implementation is always direct, never inherited (records are sealed, §9.6) —
// so R's members must MATCH the interface's, and §11.2's matching rule is exact: a member matches an interface
// member when its "parameter types are exactly equal under the interface's substitution", and rule 1's one
// permitted widening is a nullability widening, which a `string` against a `long` is not. No member of R matches
// the interface's WriteInt, so R does not conform, and §11.2's closing sentence puts the error where the
// implementing type is: "A mismatch in any position is a compile error at the implementing class." So the spec
// REJECTS this program at R's declaration. MEASURED on the staging tip (ea8020407, and again on the rebased tip
// with a freshly built bezelc): the program is ADMITTED, rc=0, and prints `done` — the declaration-site gap is
// open for the agent surface on a record (#10694). The mutant — the same record with WriteInt's parameter spelled
// `long`, the accepting twin s14_2_9807 — was measured to be admitted too (rc=0), and the same record used at a
// `where T: ISerializer` bound was measured to be REFUSED there, rc=1, "type argument `R` does not satisfy the
// constraint `where T: ISerializer` (§14.2)": the compiler knows the record does not conform when it is USED, and
// admits it where it is DECLARED.
public record R: ISerializer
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
end R;
public class Program
  public static method Main(): int
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
