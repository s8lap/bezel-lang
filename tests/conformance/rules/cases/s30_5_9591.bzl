//! case: s30_5_9591
//! doc: spec
//! section: 30.5
//! title: a function value in a Task<Object> result is tested with is and invoked after a single
//!   await
//! rule: the task may be awaited from multiple places. Every awaiter receives a borrow of the same
//!   underlying result.
//! cites: 30.5, 30.4, 12.7
//! expect: run
//! output: 6
//! issue: 9543
//! notes: The awaited Object result holds a function value formed at () -> int, so the test o is Fn
//!   succeeds (12.7, function-typed targets, identity of the function type) and the narrowed value
//!   is invoked. Admitting twin from the #9543 lane D review; stdout only.
module Conf;
type Fn := () -> int;
// trace: the three tasks yield function values returning 1, 2, 3, each formed at () -> int (12.7)
// trace: o is Fn is true each time, so t = 1 + 2 + 3 = 6

public class Program
  static async method A(k: int): Task<Object>
    return lambda() => k;
  end A;

  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 3 do
      using var tk := Program.A(i + 1);
      var o := await tk;
      if o is Fn then
        t := t + (o as Fn)!();
      end if;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
