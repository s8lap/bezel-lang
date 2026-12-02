//! case: s30_14_9964
//! doc: spec
//! section: 30.14
//! title: a record with an enum field is sendable as a spawn argument
//! rule: a **record** is sendable iff it is not borrow-bearing and every field's type is sendable
//! cites: 30.14, 9.7
//! expect: accept
//! issue: 10040
//! notes: Harvested from the #10040 review (rev-m66). Over-rejection control: enums stay sendable.
module Conf;
// trace: DayOfWeek is an enum, a value type that is not a reference type, so F is not borrow-carrying; all enums are sendable, so R is sendable.

import System.Threading;

public record R(F: DayOfWeek);

public class Worker
  public static method Run(r: R): int
    return 1;
  end Run;
end Worker;

public class Program
  public static method Mk(f: DayOfWeek): owned Task<int>
    return Domain.Spawn(Worker.Run, new R(f));
  end Mk;
end Program;
