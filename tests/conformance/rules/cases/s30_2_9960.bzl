//! case: s30_2_9960
//! doc: spec
//! section: 30.2
//! title: await re-raises a faulted task's exception and a function value result is callable otherwise
//! rule: If the task is faulted, `await` re-raises the exception.
//! cites: 30.2
//! expect: run
//! stdout: 10000
//! issue: 9543
//! notes: Harvested from the lane D review (rev-c37, #9543). LEAK-ONLY value as above (the fix freed the odd-iteration task's result slot); stdout pins the await-re-raise rule.
module Conf;
// trace: odd i throws inside the task; await re-raises it, the catch arm adds 1 (100 odd values, 100). Even i returns lambda() => i, which adds i (the even values 0 through 198 sum to 9900). The total is 10000.

type Fn := () -> int;

public class Program
  static async method AF(k: int): Task<Object>
    await Task.Delay(1);
    if k mod 2 = 1 then
      throw new InvalidOperationException("odd");
    end if;
    return lambda() => k;
  end AF;

  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 200 do
      try
        using var tk := Program.AF(i);
        var o := await tk;
        t := t + (o as Fn)!();
      catch
        InvalidOperationException => do t := t + 1; end
      end try;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
