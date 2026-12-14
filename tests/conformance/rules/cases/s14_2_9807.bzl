//! case: s14_2_9807
//! doc: spec
//! section: 14.2
//! title: a record that lists ISerializer and declares its whole surface conforms
//! rule: spec §14.2 (v0.361) rule 2: "T is a record that lists I (or any interface extending I) in its
//!   inheritance clause and declares matching members".
//! cites: 14.2, 11.2, 9.6, 2.14
//! expect: accept
//! notes: The accepting twin of the record-form divergence rows s14_2_9805 and s14_2_9806 — the same record
//!   declaring the whole surface, so it declares matching members and conforms. The accepting twin OF
//!   s14_2_9806.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members, and R lists ISerializer in its inheritance clause
// and declares all thirteen with exactly those signatures. §14.2 rule 2 states the requirement a record's
// conformance to a listed interface has: "T is a record that lists I (or any interface extending I) in its
// inheritance clause and declares matching members" — and R declares them, so R conforms to ISerializer, exactly
// as the class form does (s11_2_9803). MEASURED on the staging tip (ea8020407, and again on the rebased tip with a
// freshly built bezelc): the file compiles as a library, rc=0. The mutant — the same record with WriteInt's parameter spelled
// `string` (s14_2_9806) — is the spec's REJECT but is ADMITTED today (rc=0), which is the divergence that row
// records; and the same record with no member at all (s14_2_9805) is admitted today for the same reason.
public record R: ISerializer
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
end R;
