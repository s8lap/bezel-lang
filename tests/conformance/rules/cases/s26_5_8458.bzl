//! case: s26_5_8458
//! doc: spec
//! section: 26.5
//! title: an extension on IEnumerable<long> is not found on a Range<int> receiver
//! rule: the access names no member and is a compile error at the name
//! cites: 12.9, 16.3, 26.4
//! expect: reject
//! diagnostic: member surface
//! issue: 8536
//! notes: Harvested from the rev-m38 review, rewritten to count rather than add so the block-level T needs no arithmetic bound (spec 26.4 reads each block member as a generic method). Range<T> implements IEnumerable<T> (spec 16.3). Refused on every tree including before the fix, so it pins that the fix did not widen head matching. The admitting counterpart is range_ext_concrete_head_int.
module Conf;
// trace: (1..3) is Range<int>; Range<int> implements IEnumerable<int> only; variance applies only to reference type arguments (spec 12.9), so IEnumerable<int> is not IEnumerable<long>. The extension block therefore does not apply and nothing supplies Z, so the access names no member.
extension IEnumerable<long>
  public method Z(): int => 1;
end;
public class C
  public static method Main(): int
    Console.WriteLine((1..3).Z());
    return 0;
  end Main;
end C;
