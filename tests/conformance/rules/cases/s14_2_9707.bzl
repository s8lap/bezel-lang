//! case: s14_2_9707
//! doc: spec
//! section: 14.2
//! title: a record that lists IEnumerable<char> is refused at an IEnumerable<int> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10532
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10532_reject_record_ienum_char_at_ienum_int).
module Conf;
// trace: R lists IEnumerable<char> in its inheritance clause and declares the member that head requires, so R is a well-formed record that CONFORMS to IEnumerable<char> and to no other instantiation of that head. §14.2 rule 2 reads what R LISTS and §14.1 makes the reading exact: an instantiation is the constructed type obtained by SUBSTITUTING type arguments for its type parameters, so the head R lists is IEnumerable<char> and the head the bound names is IEnumerable<int>. No conformance rule makes R conform to that instantiation, so the type argument R fails the bound and the one error is at that site.
public record R: IEnumerable<char>
  private _src: Array<char>;
  public constructor()
    _src := ['a', 'b'];
  end constructor;
  public method GetEnumerator(): owned IEnumerator<char>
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
