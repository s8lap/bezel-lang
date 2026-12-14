//! case: s14_2_9736
//! doc: spec
//! section: 14.2
//! title: a string is refused at an IEnumerable<int> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1, 9.6
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe battery2/m9713_badarg). The accepting
//!   twin s14_2_9713 is the same program with the bound naming IEnumerable<char>. A primitive's conformance is its own
//!   declaration's list (14.2 rule 5), not the bound's, so the two ends of the pair differ in the bound only.
module Conf;
// trace: A primitive conforms to the interfaces its standard-library declaration lists (14.2 rule 5), and stdlib §9.6
// declares string's conformances — IEnumerable<char> is one of them, IEnumerable<int> is not. §14.1 makes the reading
// exact — an instantiation is the constructed type obtained by substituting type arguments for its type parameters — so
// the head string declares is IEnumerable<char> and the bound names IEnumerable<int>. The two instantiations differ, so
// the type argument fails the bound and the one error is at that site. The accepting twin s14_2_9713 is the same program
// with the bound naming IEnumerable<char>, which is the instantiation string does list.
public class Repo<T> where T: IEnumerable<int>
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
