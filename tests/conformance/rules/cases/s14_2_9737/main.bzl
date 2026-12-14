//! case: s14_2_9737
//! doc: spec
//! section: 14.2
//! title: a class inheriting the stdlib ISerializer surface from an imported base conforms at that bound
//! rule: Implementation may be direct (the class declares the matching members), inherited (a base class declares them),
//!   or compiler-generated (the implicit `Dispose`).
//! cites: 14.2, 11.2, 2.14, 2.8.2
//! expect: run
//! stdout: str:ab;
//! notes: Harvested from the #10244 producer (r46-prod-10244-ff2, corpus-candidates/xmod_imported_base). The shape the
//!   spec decides independently of the #10244 fix: the implementation of a listed interface may be inherited from a base
//!   class, and here that base class lives in another module. No member is reached through an interface-typed receiver,
//!   so the case does not depend on the fix.
module Conf;
import Lib;
// trace: stdlib §2.14 declares ISerializer's thirteen members, and the imported SBase declares all thirteen and lists
// ISerializer, so SBase is a class that conforms to ISerializer (14.2 rule 1: a class that lists I in its inheritance
// clause). MySer lists SBase in its own inheritance clause and lists ISerializer beside it, and the implementation of
// the listed interface is the INHERITED one — 14.2 rule 1's arms say the implementation may be direct, inherited (a base
// class declares them), or compiler-generated — so MySer conforms to ISerializer too, and the bound `where T: ISerializer`
// admits `Repo<MySer>`. The conformance crosses the module boundary unchanged (§2.8.2: a public declaration's use in
// another module is not restricted relative to same-module use). The program calls the inherited WriteString, which
// appends `str:ab;` to SBase's Log, so the line is str:ab;. The mutant — the same program with the bound naming
// IDeserializer, which MySer does not list and does not inherit — was measured to be refused at that bound, the
// diagnostic reading "type argument MySer does not satisfy the constraint where T: IDeserializer", so the case
// discriminates.
public class MySer: SBase, ISerializer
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
