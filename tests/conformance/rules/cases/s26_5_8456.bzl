//! case: s26_5_8456
//! doc: spec
//! section: 26.5
//! title: an extension on IEnumerable<int> reaches a Range<int> receiver
//! rule: When an extension block is declared on a generic type (e.g. `extension IEnumerable<T>`), the block-level type parameter is inferred from the receiver's type
//! cites: 16.3, 26.4
//! expect: run
//! output: 6
//! issue: 8536
//! notes: Harvested from the rev-m38 review, rewritten to count rather than add so the block-level T needs no arithmetic bound (spec 26.4 reads each block member as a generic method). Range<T> implements IEnumerable<T> (spec 16.3). The concrete head is the admitting counterpart of the refused heads in this batch (the same call with the head changed to string, long, ICollection<T> or Array<T>).
module Conf;
// trace: (1..3) is Range<int>, which implements IEnumerable<int> (spec 16.3), so the extension on IEnumerable<int> applies; it sums 1+2+3 = 6.
extension IEnumerable<int>
  public method Z(): int
    var s := 0;
    for var x in this do s := s + x; end for;
    return s;
  end Z;
end;
public class C
  public static method Main(): int
    Console.WriteLine((1..3).Z());
    return 0;
  end Main;
end C;
