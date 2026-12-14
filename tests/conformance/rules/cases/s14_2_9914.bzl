//! case: s14_2_9914
//! doc: spec
//! section: 14.2
//! title: a Dictionary<int, int> satisfies a declared bound naming IEnumerable<DictionaryEntry<int, int>>
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1, 4.8, 4.1, 4.12
//! expect: run
//! stdout: ok
//! issue: 10708
//! notes: Harvested from the r46-rev-ff-10708 review (probe n1_dict_at_de_int_int, the ADMITTING TWIN of s14_2_9915). The arity-2
//!   built-in map at a DECLARED bound: the map's element type is the CONSTRUCTED DictionaryEntry<K, V> (stdlib §4.8), not K and not
//!   V, so the bound that names IEnumerable<DictionaryEntry<int, int>> is satisfied by Dictionary<int, int>.
//!   Trace: stdlib §4.8 declares `public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>`; stdlib §4.1 declares
//!   `public interface ICollection<T>: IReadOnlyCollection<T>`; stdlib §4.12 declares `public interface IReadOnlyCollection<T>:
//!   IEnumerable<T>`. So the instantiation Dictionary<int, int> lists ICollection<DictionaryEntry<int, int>> and reaches
//!   IEnumerable<DictionaryEntry<int, int>> — the instantiation the bound names, and no other instantiation of that head. §14.1 makes
//!   the reading exact (an instantiation is the constructed type obtained by substituting type arguments for its type parameters), and
//!   §14.2 rule 1 admits exactly the substitutions for which T conforms to the named interface, so the type argument satisfies the
//!   bound, the program compiles, and it prints ok.
//!   The rejecting twin is s14_2_9915, the same program with the bound naming a DIFFERENT element type.
//!   MEASURED: this program compiles and prints ok on all three arms (the pre-#10708 staging tip 0e6959780, the rejected ancestor
//!   88e71f247, and the fix-forward 9c2117aed) — the declared-bound shape does NOT crash; only the CALL-SITE shape of s14_5_9900
//!   does. The row is a conformance pin for the arity-2 element type at a declared bound, which is what the corpus could not see.
module Conf;

public class Repo<T> where T: IEnumerable<DictionaryEntry<int, int>>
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
