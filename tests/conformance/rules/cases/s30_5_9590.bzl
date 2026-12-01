//! case: s30_5_9590
//! doc: spec
//! section: 30.5
//! title: a function value in a Task<Object> result is read at every await of the task inside an
//!   inner loop
//! rule: the task may be awaited from multiple places. Every awaiter receives a borrow of the same
//!   underlying result.
//! cites: 30.5, 30.4, 28.9
//! expect: run
//! output: 12
//! issue: 9543
//! notes: Task<Object> is Pattern A: every await of the one task borrows the same result. The
//!   result holds a function value that captures k, and the read at each await of the inner loop
//!   invokes it. Admitting twin from the #9543 lane D review; it pins the stdout only.
module Conf;
type Fn := () -> int;
// trace: i = 0, 1, 2 gives tasks whose function value returns 1, 2, 3
// trace: each task is awaited twice (j = 0, 1) and the value read is invoked each time: 2 * (1 + 2 + 3) = 12

public class Program
  static async method A(k: int): Task<Object>
    return lambda() => k;
  end A;

  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 3 do
      using var tk := Program.A(i + 1);
      for var j in 0 ..< 2 do
        var o := await tk;
        t := t + (o as Fn)!();
      end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
