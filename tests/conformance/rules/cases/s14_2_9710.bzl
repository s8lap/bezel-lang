//! case: s14_2_9710
//! doc: spec
//! section: 14.2
//! title: a class that lists IList<int> WITH the head's member set conforms at an IEnumerable<int> bound
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10532/#10533/#10686 review (r46-rev-m169, probe s14_2_10532_twin_class_ilist_int).
module Conf;
// trace: §14.2 rule 1: T is a class that lists I (or any interface extending I) in its inheritance clause. IList<T> extends IReadOnlyList<T> and ICollection<T>, which extend IReadOnlyCollection<T>, which extends IEnumerable<T> (stdlib §4.12) — the ELEMENT TYPE rides the extension edge, so the class conforms at IEnumerable<int>.
public class MyList: IList<int>
  private _a: Array<int>;
  public constructor()
    _a := [1, 2, 3];
  end constructor;
  public pure property Count: int => _a.Count;
  public property IsReadOnly: bool => false;
  public property [i: int]: int
    get => _a[i];
    set => _a[i] := value;
  end;
  public method Add(item: int)
  end Add;
  public method Clear()
  end Clear;
  public method Contains(item: int): bool
    return true;
  end Contains;
  public method Remove(item: int): bool
    return false;
  end Remove;
  public method Insert(index: int, item: int)
  end Insert;
  public method GetEnumerator(): owned IEnumerator<int>
    return _a.GetEnumerator();
  end GetEnumerator;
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
