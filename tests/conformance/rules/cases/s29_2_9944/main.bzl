//! case: s29_2_9944
//! doc: spec
//! section: 29.2
//! title: an importer override of an imported generic source enumerator is iterated
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 12.1
//! expect: run
//! output: 6
//!   6
//!   6
//! issue: 10900
//! notes: Harvested from the rv-10009 review.
module Conf;
import Lib;
public class CDer: GSrc<int>
  public constructor(tag: int) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnT<int>(3);
  end GetEnumerator;
end CDer;
public class Program
  public static method F(s: IEnumerable<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end F;
  public static method Main()
    var b: GSrc<int> := new CDer(1);
    var n_b := 0;
    for var x in b do n_b := n_b + x; end for;
    Console.WriteLine(n_b);
    Console.WriteLine(b.Sum());
    Console.WriteLine(F(b));
  end Main;
end Program;
