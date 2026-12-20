//! case: s14_2_9735
//! doc: spec
//! section: 14.2
//! title: a user class that lists IList<string> is refused at an IEnumerable<int> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2, 14.1, 4.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe arrprobe/user_IList<string>_at_IEnum<int>).
//!   The class head reaches the bound's interface through the extension chain rather than naming it, so this is the
//!   counterpart of s14_2_9734 on the other side of the chain. The accepting twin is the same program with the bound
//!   naming IEnumerable<string>, which was measured to compile and print `ok`.
module Conf;
// trace: MyList lists IList<string> in its inheritance clause and declares the members that head requires (stdlib
// §4.1), so it is a well-formed class. Its own iteration interface is reached through the chain — IList<T> :
// IReadOnlyList<T>, ICollection<T> and IReadOnlyCollection<T> : IEnumerable<T> (stdlib §4.1, §4.12) — so it conforms to
// IEnumerable<string> and to no other instantiation of that head. §14.2 rule 1 reads what a class LISTS and rule 3
// carries the extension chain, and §14.1 makes the reading exact — an instantiation is the constructed type obtained by
// substituting type arguments for its type parameters — so the head MyList lists is IEnumerable<string> while the bound
// names IEnumerable<int>. The type argument therefore fails the bound and the one error is at that site. The accepting
// twin is the same program with the bound naming IEnumerable<string>: that instantiation is the one MyList reaches, so
// the bound holds.
public class MyList: IList<string>
  private _a: Array<string>;
  public constructor() _a := ["a"]; end constructor;
  public pure property Count: int => _a.Count;
  public property IsReadOnly: bool => false;
  public property [i: int]: string
    get => _a[i];
    set => _a[i] := value;
  end;
  public method Add(item: string) end Add;
  public method Clear() end Clear;
  public method Contains(item: string): bool => true;
  public method Remove(item: string): bool => false;
  public method Insert(index: int, item: string) end Insert;
  public method GetEnumerator(): owned IEnumerator<string> => _a.GetEnumerator();
end MyList;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<MyList>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
