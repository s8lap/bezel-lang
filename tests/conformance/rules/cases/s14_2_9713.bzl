//! case: s14_2_9713
//! doc: spec
//! section: 14.2
//! title: a string conforms at an IEnumerable<char> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10532_twin_string_at_ienum_char).
module Conf;
// trace: §14.2 rule 5: T is a primitive. A primitive conforms to the interfaces its standard-library declaration lists; stdlib §9.6 declares string's conformances and IEnumerable<char> is one of them.
public class Repo<T> where T: IEnumerable<char>
end Repo;
public class Use
  private _r: Repo<string>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
