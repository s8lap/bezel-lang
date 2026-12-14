//! case: s14_2_9805
//! doc: spec
//! section: 14.2
//! title: a record that lists ISerializer and declares none of its members is refused at its declaration
//! rule: spec §14.2 (v0.361) rule 2: "T is a record that lists I (or any interface extending I) in its
//!   inheritance clause and declares matching members" — and §11.2 (v0.361): "A mismatch in any position is
//!   a compile error at the implementing class".
//! cites: 14.2, 11.2, 9.6, 2.14
//! expect: reject
//! diagnostic: declares matching members
//! issue: 10694
//! notes: Harvested from the #10244 review (r46-prod-harvest-10244) and the coordinator's follow-up. The
//!   declaration-site gap, in its RECORD form: the #10244 stack closed it for CLASSES (a class that lists
//!   ISerializer and declares none of its members is refused today — s11_2_9801), and the corpus already
//!   carries the ENUM form as a known divergence (s10_5_9701, #10694). The record form is the same gap and
//!   is STILL OPEN: the compiler admits this program today, so the row records the spec's verdict and the
//!   divergence. The accepting twin OF s14_2_9806 is the same record declaring the whole surface.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members — WriteInt(long), WriteUInt(ulong),
// WriteFloat(double), WriteDecimal(decimal), WriteBool(bool), WriteString(string), WriteChar(char), WriteNull(),
// BeginObject(int), WriteFieldName(string), EndObject(), BeginArray(int), EndArray() — and R lists ISerializer
// in its inheritance clause while declaring none of them. §14.2 rule 2 states what a record's conformance to a
// listed interface requires: "T is a record that lists I (or any interface extending I) in its inheritance clause
// and declares matching members" — the record's implementation is always direct, never inherited (records are
// sealed, §9.6) — so R declares no matching member and does not conform to ISerializer. §11.2's matching rule
// says what a member must be for the match ("parameter types that are exactly equal under the interface's
// substitution"), and its closing sentence puts the error where the implementing type is: "A mismatch in any
// position is a compile error at the implementing class." So the spec REJECTS this program at R's declaration.
// MEASURED on the staging tip (ea8020407, and again on the rebased tip with a freshly built bezelc): the program
// is ADMITTED, rc=0, and prints `done` — the declaration-site gap is open for the agent surface on a record
// (#10694). The mutant — the same record listing a USER interface (`IFace`) with the same single member instead
// of ISerializer — was measured to be REFUSED at R's declaration, rc=1, "concrete record `R` does not implement
// inherited abstract member `WriteInt` (§12.5)"; and the same record used at a `where T: ISerializer` bound was
// measured to be refused there too, rc=1, "type argument `R` does not satisfy the constraint `where T:
// ISerializer` (§14.2)". Both are the spec's verdict on the same non-conformance, so the case discriminates on
// the compile rc: the gap is at the DECLARATION site, and only on the agent surface.
public record R: ISerializer
end R;
public class Program
  public static method Main(): int
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
