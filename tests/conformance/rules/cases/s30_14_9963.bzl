//! case: s30_14_9963
//! doc: spec
//! section: 30.14
//! title: a record with a string field is sendable as a spawn argument
//! rule: Reference-typed fields whose declared types are runtime-managed
//! cites: 30.14, 9.7
//! expect: accept
//! issue: 10040
//! notes: Harvested from the #10040 review (rev-m66). The admitting twin of the Array<int> field case: only the field type differs.
module Conf;
// trace: string is runtime-managed, so F does not make R borrow-bearing (9.7); R is not borrow-bearing and its only field is sendable, so R is sendable and the spawn is admitted.

import System.Threading;

public record R(F: string);

public class Worker
  public static method Run(r: R): int
    return 1;
  end Run;
end Worker;

public class Program
  public static method Mk(f: string): owned Task<int>
    return Domain.Spawn(Worker.Run, new R(f));
  end Mk;
end Program;
