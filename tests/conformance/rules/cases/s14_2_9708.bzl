//! case: s14_2_9708
//! doc: spec
//! section: 14.2
//! title: a record that lists IEnumerable<int> is refused at an IEnumerable<char> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10532
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10532_reject_record_ienum_int_at_ienum_char).
module Conf;
// trace: The bound's own instantiation is read at the same place, so the answer does not depend on which side spells the type argument: R lists IEnumerable<int> and declares the member that head requires, so R conforms to IEnumerable<int> and to no other instantiation of that head, while the bound names IEnumerable<char>. §14.2 rule 2 reads what R LISTS and §14.1 makes the reading exact — an instantiation is the constructed type obtained by substituting type arguments for its type parameters — so the two instantiations differ and the type argument R fails the bound. The one error is at that site.
public record R: IEnumerable<int>
  private _src: Array<int>;
  public constructor()
    _src := [1, 2];
  end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return _src.GetEnumerator();
  end GetEnumerator;
end R;
public class Repo<T> where T: IEnumerable<char>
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
