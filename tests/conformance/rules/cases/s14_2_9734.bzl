//! case: s14_2_9734
//! doc: spec
//! section: 14.2
//! title: a user class that lists IEnumerable<char> is refused at an IEnumerable<int> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1, 4.12
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe arrprobe/user_IEnum<char>_at_IEnum<int>).
//!   The class head is the tell: the same mismatch spelled on a user class IS refused, while the built-in generic of
//!   s14_2_9731 is not (#10696). The accepting twin is the same program with the bound naming IEnumerable<char>, which
//!   was measured to compile and print `ok`.
module Conf;
// trace: MyChars lists IEnumerable<char> in its inheritance clause and declares the member that head requires
// (stdlib §4.12), so it is a well-formed class that CONFORMS to IEnumerable<char> and to no other instantiation of that
// head. §14.2 rule 1 reads what a class LISTS, and §14.1 makes the reading exact — an instantiation is the constructed
// type obtained by substituting type arguments for its type parameters — so the head MyChars lists is IEnumerable<char>
// while the bound names IEnumerable<int>. No conformance rule makes MyChars conform to that instantiation, so the type
// argument fails the bound and the one error is at that site. The accepting twin is the same program with the bound
// naming IEnumerable<char>: that instantiation is the one MyChars lists, so the bound holds.
public class MyChars: IEnumerable<char>
  private _a: Array<char>;
  public constructor() _a := ['a']; end constructor;
  public method GetEnumerator(): owned IEnumerator<char> => _a.GetEnumerator();
end MyChars;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<MyChars>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
