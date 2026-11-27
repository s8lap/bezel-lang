//! case: s29_2_9902
//! doc: spec
//! section: 29.2
//! title: a for-in over owned collection-interface call sources of four head types
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, stdlib 4.1
//! expect: run
//! stdout: 6200
//! notes: Harvested from the #9617 review (r43-rev-m257-9617, g_iro). IReadOnlyList, ICollection and
//!   IList all extend IEnumerable<T> (stdlib 4.1), so each source is iterated by the IEnumerable
//!   desugaring whatever the collection behind it (Array, LinkedList or Set). Per iteration: 2 + 3 = 5,
//!   5, 4 + 5 = 9, 5 and 3 + 4 = 7, so 31 per iteration, 6200 over 200. The Set loop adds 3 and 4 in
//!   either order.
module Conf;

public class Program
  method MkRO(): owned IReadOnlyList<string>
    var arr: Array<string> := [];
    arr.Add("ab");
    arr.Add("cde");
    return arr;
  end MkRO;

  method MkC(): owned ICollection<string>
    var arr: Array<string> := [];
    arr.Add("ab");
    arr.Add("cde");
    return arr;
  end MkC;

  method MkI(): owned IList<int>
    var arr: Array<int> := [];
    arr.Add(4);
    arr.Add(5);
    return arr;
  end MkI;

  method MkLL(): owned ICollection<string>
    var l := new LinkedList<string>();
    l.Add("ab");
    l.Add("cde");
    return l;
  end MkLL;

  method MkSet(): owned ICollection<int>
    var s := new Set<int>();
    s.Add(3);
    s.Add(4);
    return s;
  end MkSet;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 200 do
      for var s in p.MkRO() do t := t + s.Length; end for;
      for var s in p.MkC() do t := t + s.Length; end for;
      for var n in p.MkI() do t := t + n; end for;
      for var s in p.MkLL() do t := t + s.Length; end for;
      for var n in p.MkSet() do t := t + n; end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
