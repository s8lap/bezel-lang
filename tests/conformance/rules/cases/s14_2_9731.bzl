//! case: s14_2_9731
//! doc: spec
//! section: 14.2
//! title: an Array<string> is refused at an IEnumerable<int> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1, 4.4
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10696
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe arrprobe/Array<string>_at_IEnum<int>).
//!   The accepting twin s14_2_9709 is the same program with Array<int>. The compiler admits this program today — a
//!   built-in generic's element type is not substituted when the bound's conformance is checked (#10696) — so the
//!   row records the spec's verdict and the divergence.
module Conf;
// trace: stdlib §4.4 declares `class Array<T>: IList<T>`, and stdlib §4.1's borrowing collection family reaches
// IEnumerable<T> (IList<T> : IReadOnlyList<T>, ICollection<T>; IReadOnlyCollection<T> : IEnumerable<T>), so the
// instantiation Array<string> conforms to IEnumerable<string> and to no other instantiation of that head. §14.1 makes
// the reading exact — an instantiation is the constructed type obtained by substituting type arguments for its type
// parameters — so the head Array<string> lists is IEnumerable<string>, while the bound names IEnumerable<int>. §14.2
// rule 1 reads the class's own inheritance clause (a class conforms to the interface it lists, or one extending it)
// and rule 3 carries the extension chain, and no conformance rule makes Array<string> conform to IEnumerable<int>, so
// the type argument fails the bound and the one error is at that site. The accepting twin s14_2_9709 is the same
// program with Array<int>, which lists IEnumerable<int> and is admitted.
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<Array<string>>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
