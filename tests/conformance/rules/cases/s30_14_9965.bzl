//! case: s30_14_9965
//! doc: spec
//! section: 30.14
//! title: a record that nests a value record of sendable fields is sendable as a spawn argument
//! rule: a **record** is sendable iff it is not borrow-bearing and every field's type is sendable
//! cites: 30.14, 9.7
//! expect: accept
//! issue: 10040
//! notes: Harvested from the #10040 review (rev-m66). Over-rejection control for transitivity.
module Conf;
// trace: In has an int and a string field, neither borrow-carrying, so In is not borrow-bearing and is sendable; R's field F: In is a sendable value type, so R is sendable.

import System.Threading;

public record In(A: int, B: string);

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
