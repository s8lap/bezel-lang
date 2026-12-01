//! case: s30_2_9900
//! doc: spec
//! section: 30.2
//! title: awaiting a generic async method whose expression body throws re-raises the exception at the await
//! rule: If the task is faulted, `await` re-raises the exception.
//! cites: 30.2, 30.1, 22.2
//! expect: run
//! output: boom 0
//!   boom 1
//!   boom 2
//! issue: 9017
//! notes: Harvested from the #9017 review (rev-m39, probe 9017_s_thr; written fresh from 30.2 with the
//!   caught message printed, the probe counted nothing and printed "done"). `Thr<T>` declares
//!   `Task<T>` with a throwing expression body; the call returns a faulted task (30.9) and each await
//!   re-raises, so the catch arm runs once per pass, with that pass's message.
module Conf;
// trace: Thr<string>("a" + i) throws InvalidOperationException("boom " + i); the await re-raises it
// trace: and the arm prints the message: "boom 0", "boom 1", "boom 2"

public class Program
  public static async method Thr<T>(x: T, i: int): Task<T> => throw new InvalidOperationException("boom " + i.ToString());

  public static async method Run(): Task<int>
    for var i in 0 ..< 3 do
      try
        var z := await Thr<string>("a" + i.ToString(), i);
        Console.WriteLine("no throw");
      catch
        var ex: InvalidOperationException => Console.WriteLine(ex.Message)
      end try;
    end for;
    return 0;
  end Run;

  public static method Main()
    var r := Run().Result;
  end Main;
end Program;
