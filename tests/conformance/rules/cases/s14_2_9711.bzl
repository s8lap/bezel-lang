//! case: s14_2_9711
//! doc: spec
//! section: 14.2
//! title: an interface extending IGrouping<int, string> conforms at an IEnumerable<string> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10532_twin_igrouping_string).
module Conf;
// trace: §14.2 rule 3: T is an interface that has I in its extension chain. stdlib §5 declares IGrouping<TKey, T> extending IEnumerable<T> — the SECOND argument rides that edge, so IGrouping<int, string> conforms at IEnumerable<string> and at no other instantiation.
public interface IThing: IGrouping<int, string>
end IThing;
public class Repo<T> where T: IEnumerable<string>
end Repo;
public class Use
  private _r: Repo<IThing>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
