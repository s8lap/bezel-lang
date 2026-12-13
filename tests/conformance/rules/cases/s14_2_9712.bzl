//! case: s14_2_9712
//! doc: spec
//! section: 14.2
//! title: a record listing IEnumerable<int> WITH the head's member conforms at that bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10532_twin_record_ienum_int).
module Conf;
// trace: §14.2 rule 2: T is a record that lists I (or any interface extending I) in its inheritance clause AND declares matching members. The record lists the SAME instantiation the bound spells and declares GetEnumerator (stdlib §4.12), so both halves of rule 2 hold.
public record R: IEnumerable<int>
  private _src: Array<int>;
  public constructor()
    _src := [1, 2];
  end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return _src.GetEnumerator();
  end GetEnumerator;
end R;
public class Repo<T> where T: IEnumerable<int>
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
