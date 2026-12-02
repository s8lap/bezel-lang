//! case: s30_14_9960
//! doc: spec
//! section: 30.14
//! title: a record with an Array<int> field is borrow-bearing and not sendable as a spawn argument
//! rule: a **record** is sendable iff it is not borrow-bearing and every field's type is sendable
//! cites: 30.14, 9.7
//! expect: reject
//! diagnostic: sendable
//! issue: 10040
//! notes: Harvested from the #10040 review (rev-m66). The twin with a string field is the admitting case below.
module Conf;
// trace: Array<int> is a class type, so the field F is borrow-carrying (9.7 bullet 1, reference type), R is borrow-bearing, and a record is sendable only if not borrow-bearing: the Domain.Spawn argument is not sendable.

import System.Threading;

public record R(F: Array<int>);

public class Worker
  public static method Run(r: R): int
    return 1;
  end Run;
end Worker;

public class Program
  public static method Mk(f: Array<int>): owned Task<int>
    return Domain.Spawn(Worker.Run, new R(f));
  end Mk;
end Program;
