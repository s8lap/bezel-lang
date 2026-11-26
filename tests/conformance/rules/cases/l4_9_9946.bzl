//! case: l4_9_9946
//! doc: stdlib
//! section: 4.9
//! title: Concat, Union and Any are offered on a borrowing Array, the receiver an OwningDictionary lacks
//! rule: public class Array<T>: IList<T>, ICollectionLiteralTarget<Array<T>, T>
//! cites: 4.4, 5, 26.5
//! expect: run
//! output: 4 3 True
//! notes: Harvested from the #9345 review (r43-rev-m155-9345, arr_Concat / arr_Union / arr_Any, byte-identical
//!   on base and tip). Array<T> implements IList<T> and so IEnumerable<T> (stdlib 4.4), so the stdlib 5
//!   operators are extension candidates (26.5 rule 2). Trace: [1, 2] concat [2, 3] has 4 elements; their
//!   union has 3 (1, 2, 3); a non-empty array has Any. Accepting twin of l4_9_9940, l4_9_9942 and l4_9_9943.
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>();
    a.Add(1);
    a.Add(2);
    var b := new Array<int>();
    b.Add(2);
    b.Add(3);
    var c := a.Concat(b).ToArray();
    var u := a.Union(b).ToArray();
    Console.WriteLine($"{c.Count} {u.Count} {a.Any()}");
  end Main;
end Program;
