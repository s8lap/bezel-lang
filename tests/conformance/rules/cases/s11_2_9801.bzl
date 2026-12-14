//! case: s11_2_9801
//! doc: spec
//! section: 11.2
//! title: a class that lists ISerializer and declares none of its members is refused at its declaration
//! rule: spec §11.2 (v0.361): "A class implements an interface implicitly: by declaring matching public
//!   members" — and "A mismatch in any position is a compile error at the implementing class".
//! cites: 11.2, 14.2, 2.14
//! expect: reject
//! diagnostic: matching public members
//! issue: 10244
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probe decl_nothing). The declaration-site
//!   gap the #10244 stack closed: a class that lists ISerializer and declares none of its members does not
//!   implement it, and the refusal lands at the class. The compiler refuses this program today (the
//!   declaration-site check came in with ac7627c97), so this is an ordinary green reject row and #10244 is
//!   named as the tracker the shape belongs to. The accepting twin IS s11_2_9803.
module Conf;
// trace: stdlib §2.14 declares ISerializer's thirteen members — WriteInt(long), WriteUInt(ulong),
// WriteFloat(double), WriteDecimal(decimal), WriteBool(bool), WriteString(string), WriteChar(char), WriteNull(),
// BeginObject(int), WriteFieldName(string), EndObject(), BeginArray(int), EndArray() — and MySer lists ISerializer
// in its inheritance clause while declaring none of them. §11.2 says a class implements an interface implicitly
// BY DECLARING matching public members, and §14.2 rule 1 gives the same rule its conformance form: "Implementation
// may be direct (the class declares the matching members), inherited (a base class declares them), or
// compiler-generated (the implicit `Dispose`)". MySer is none of the three — it declares no member, it has no base
// class to inherit one from, and the compiler-generated arm is the implicit Dispose alone — so the class does not
// implement the interface it lists, and §11.2's closing sentence puts the error where the implementing class is:
// "A mismatch in any position is a compile error at the implementing class." MEASURED on the staging tip
// (ea8020407): the program is refused at MySer's declaration, the diagnostic reading "class `MySer` implements
// `ISerializer` but does not declare it (`WriteInt`)". The accepting twin — the same class declaring the whole
// surface — is s11_2_9803 and was measured to compile and print `str:ab` / `done`, so the case discriminates on
// the compile rc.
public class MySer: ISerializer
end MySer;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
