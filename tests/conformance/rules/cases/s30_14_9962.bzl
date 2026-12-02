//! case: s30_14_9962
//! doc: spec
//! section: 30.14
//! title: a record that nests a borrow-bearing record is itself borrow-bearing and not sendable
//! rule: a **record** is sendable iff it is not borrow-bearing and every field's type is sendable
//! cites: 30.14, 9.7
//! expect: reject
//! diagnostic: sendable
//! issue: 10040
//! notes: Harvested from the #10040 review (rev-m66). The transitivity bullet of 9.7.
module Conf;
// trace: In holds the borrow-carrying field A: Array<int>, so In is borrow-bearing; R's field F: In is borrow-carrying by transitivity (9.7 bullet 3), so R is borrow-bearing and not sendable.

import System.Threading;

public record In(A: Array<int>);

public record R(F: In);

public class Worker
  public static method Run(r: R): int
    return 1;
  end Run;
end Worker;

public class Program
  public static method Mk(f: In): owned Task<int>
    return Domain.Spawn(Worker.Run, new R(f));
  end Mk;
end Program;
