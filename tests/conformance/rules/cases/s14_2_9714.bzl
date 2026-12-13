//! case: s14_2_9714
//! doc: spec
//! section: 14.2
//! title: an enum listing IFormattable with no ToString(format) is refused at that bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10533
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10533_reject_enum_iformattable_no_member).
module Conf;
// trace: §14.2 rule 4: T is an enum that lists I (or any interface extending I) in its inheritance clause AND declares the matching public members (§10.5). stdlib §2.18 declares `method ToString(format: string): string;` on IFormattable; the enum declares no member, so the member half of rule 4 is unmet.
public enum E: IFormattable
  A, B;
end E;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<E>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
