//! case: s29_2_9901
//! doc: spec
//! section: 29.2
//! title: two nested for-in loops over owned IList call sources
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, stdlib 4.1
//! expect: run
//! stdout: 4000
//! notes: Harvested from the #9617 review (r43-rev-m257-9617, d_nested). Each of the two loops visits
//!   "ab" and "cde" in order, so the four (s, u) pairs add (2 + 2) + (2 + 3) + (3 + 2) + (3 + 3) = 20
//!   per iteration, 4000 over 200.
module Conf;

public class Program
  method MkList(): owned IList<string>
    var arr: Array<string> := [];
    arr.Add("ab");
    arr.Add("cde");
    return arr;
  end MkList;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 200 do
      for var s in p.MkList() do
        for var u in p.MkList() do
          t := t + s.Length + u.Length;
        end for;
      end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
