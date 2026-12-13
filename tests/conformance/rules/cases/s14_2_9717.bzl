//! case: s14_2_9717
//! doc: spec
//! section: 14.2
//! title: a record listing ISerializable with no Serialize is refused at that bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10686
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10686_reject_record_iserifiable_no_member).
module Conf;
// trace: R lists ISerializable in its inheritance clause but declares no member; stdlib §2.14 declares `method Serialize(s: ISerializer);` on that head, so R does not conform to ISerializable (§14.2 rule 2); `where T: ISerializable` admits exactly the substitutions that conform, so the type argument R fails the constraint.
public record R: ISerializable
end R;
public class Repo<T> where T: ISerializable
end Repo;
public class Use
  private _r: Repo<R>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
