//! case: s9_7_9960
//! doc: spec
//! section: 9.7
//! title: a function value read from a completed task stays callable after the task is disposed
//! rule: runtime-managed values have unbounded lifetime by construction, so no borrow-lifetime rules apply
//! cites: 9.7, 28.9
//! expect: run
//! stdout: 39800
//! issue: 9543
//! notes: Harvested from the lane D review (rev-c37, #9543). LEAK-ONLY value: the lane D fix cleared a leak, which a corpus run row cannot see; stdout is the same on the base arm. Kept as an admitting control for the read-after-dispose shape.
module Conf;
// trace: AD(i) yields lambda() => i. Each iteration calls it once before and once after tk.Dispose(), the function value being runtime-managed and unaffected by the disposal, so each iteration adds 2 * i. The sum of i over 0..199 is 19900, so the total is 39800.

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
      t := t + (o as Fn)!();
      tk.Dispose();
      t := t + (o as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
