//! case: s14_2_9915
//! doc: spec
//! section: 14.2
//! title: a Dictionary<int, int> is refused at a bound naming a DictionaryEntry<int, string> element
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1, 12.9, 4.8, 4.1, 4.12
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10708
//! notes: Harvested from the r46-rev-ff-10708 review (probe n2_dict_at_de_int_string, the REJECTING TWIN of s14_2_9914). The bound
//!   names a DIFFERENT element VALUE type, so the map conforms to no other instantiation of the head: Dictionary<int, int> reaches
//!   IEnumerable<DictionaryEntry<int, int>> and NOT IEnumerable<DictionaryEntry<int, string>>.
//!   Trace: stdlib §4.8 declares `public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>`; stdlib §4.1 declares
//!   `public interface ICollection<T>: IReadOnlyCollection<T>`; stdlib §4.12 declares `public interface IReadOnlyCollection<T>:
//!   IEnumerable<T>`. The instantiation Dictionary<int, int> therefore lists ICollection<DictionaryEntry<int, int>> and reaches
//!   IEnumerable<DictionaryEntry<int, int>> — and no other instantiation of that head. The bound here names
//!   IEnumerable<DictionaryEntry<int, string>>, whose element type is a DIFFERENT value type: DictionaryEntry<int, int> and
//!   DictionaryEntry<int, string> are distinct (§12.9's invariance of a value-typed element), so no conformance rule makes
//!   Dictionary<int, int> conform to IEnumerable<DictionaryEntry<int, string>> and the type argument fails the bound. The diagnostic
//!   is at that one site.
//!   MEASURED: on the rejected ancestor 88e71f247 and on the fix-forward 9c2117aed this program is REJECTED with the constraint
//!   diagnostic ("type argument `Dictionary<int, int>` does not satisfy the constraint `where T: IEnumerable<DictionaryEntry<int,
//!   string>>`"); on the pre-#10708 staging tip it was ADMITTED — the arity-2 element type was not substituted then, so the
//!   comparison never saw the difference. The accepting twin is s14_2_9914, the same program with the bound naming
//!   IEnumerable<DictionaryEntry<int, int>>.
//!   This row and its twin are the pair that pins the DIVERGENCE between the two paths the corpus could not see: the declared-bound
//!   path and the call-site path of s14_5_9900.
module Conf;

public class Repo<T> where T: IEnumerable<DictionaryEntry<int, string>>
end Repo;

public class Use
  private _r: Repo<Dictionary<int, int>>?;
end Use;

public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
