//! case: l9_8_9200
//! doc: stdlib
//! section: 9.8
//! title: a plain Range<int> still answers its members and iteration after the nullable-carrier change
//! rule: `Contains(v)` is `true` iff the range is nonempty under iteration and `v` lies within the
//!   endpoint extent (exclusive upper bound excluded)
//! cites: 16.3, 9.8, 21.4
//! expect: run
//! output: 1
//!   4
//!   1
//!   True
//!   False
//!   False
//!   True
//!   4
//! issue: 10794
//! notes: Harvested from the #10794 review (rev-m104c, control plain_range_path_is_untouched,
//!   base-green). Trace for r = 1..4: Start 1, End 4, Step 1 (stdlib §9.8), IsEndInclusive True (`..`),
//!   IsOpenEnded False (neither bound null), IsEmpty False, Contains(3) True (3 lies in 1..4), and the
//!   for-loop visits 1, 2, 3, 4: n = 4.
module Conf;

public class Program
  public static method Main()
    var r: Range<int> := 1..4;
    Console.WriteLine(r.Start ?? -1);
    Console.WriteLine(r.End ?? -1);
    Console.WriteLine(r.Step);
    Console.WriteLine(r.IsEndInclusive);
    Console.WriteLine(r.IsOpenEnded);
    Console.WriteLine(r.IsEmpty);
    Console.WriteLine(r.Contains(3));
    var n: int := 0;
    for var x in r do n := n + 1; end for;
    Console.WriteLine(n);
  end Main;
end Program;
