//! case: s14_2_9716
//! doc: spec
//! section: 14.2
//! title: a record listing IFormattable WITH ToString(format) conforms at that bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10533_twin_record_iformattable).
module Conf;
// trace: §14.2 rule 2's member half is satisfied: the record DECLARES `public method ToString(format: string): string`, the member stdlib §2.18 names, so the record conforms to IFormattable.
public record R: IFormattable
  public method ToString(format: string): string
    return "R";
  end ToString;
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
