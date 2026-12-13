//! case: s14_2_9715
//! doc: spec
//! section: 14.2
//! title: a record listing IFormattable with no ToString(format) is refused at that bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10533
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10533_reject_record_iformattable_no_member).
module Conf;
// trace: §14.2 rule 2 reads the WHOLE rule — lists I (or any interface extending I) in its inheritance clause AND declares matching members — and stdlib §2.18 declares the member the rule means (`method ToString(format: string): string;`). A record that lists IFormattable and declares no ToString(format) does not conform.
public record R: IFormattable
end R;
public class Repo<T> where T: IFormattable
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
