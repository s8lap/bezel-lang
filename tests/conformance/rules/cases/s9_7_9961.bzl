//! case: s9_7_9961
//! doc: spec
//! section: 9.7
//! title: a function value narrowed from Object by an is test stays callable after its task is disposed
//! rule: runtime-managed values have unbounded lifetime by construction, so no borrow-lifetime rules apply
//! cites: 9.7, 28.9
//! expect: run
//! stdout: 19900
//! issue: 9543
//! notes: Harvested from the lane D review (rev-c37, #9543). LEAK-ONLY value as above.
module Conf;
// trace: the task is disposed before the test; o holds a function value, so `o is Fn` is true and the call adds i. The sum over 0..199 is 19900.

type Fn := () -> int;

public class Program
  static async method AD(k: int): Task<Object>
    await Task.Delay(1);
    return lambda() => k;
  end AD;

  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 200 do
      using var tk := Program.AD(i);
      var o := await tk;
      tk.Dispose();
      if o is Fn then
        t := t + (o as Fn)!();
      end if;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
