//! case: s14_2_9709
//! doc: spec
//! section: 14.2
//! title: an Array<int> conforms at an IEnumerable<int> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10532_twin_array_int_at_ienum_int).
module Conf;
// trace: §14.2 rule 5: a primitive conforms to the interfaces its standard-library declaration lists, and stdlib §4.4 declares Array<T> over IList<T>; rule 1 reads the class's own inheritance clause. Array<int> therefore conforms at IEnumerable<int>.
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<Array<int>>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
