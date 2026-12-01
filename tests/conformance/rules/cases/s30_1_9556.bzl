//! case: s30_1_9556
//! doc: spec
//! section: 30.1
//! title: an expression-bodied generic async method returns a Task of its argument at several instantiations
//! rule: If the method completes before encountering an incomplete `await`, the returned task is already in a completed state.
//! cites: 30.1, 22.2, 14.1
//! expect: run
//! output: 7
//!   hi
//!   true
//! issue: 9017
//! notes: Harvested from the #9017 review (rev-m39; written fresh from 30.1 with values printed, the
//!   probe printed only "done"). `Echo<T>` declares `Task<T>` and an expression body (22.2: the body is
//!   checked against the declared type, here T). No await inside completes later than the call, so
//!   each returned task is already completed (30.1) and awaiting it returns the value (30.2).
module Conf;
// trace: Echo<int>(7) is a completed Task<int> holding 7, Echo<string>("hi") holds hi, Echo<bool>(true)
// trace: holds true; each is awaited in Run and printed

public class Program
  public static async method Echo<T>(x: T): Task<T> => x;

  public static async method Run(): Task<int>
    var a := await Echo<int>(7);
    var b := await Echo<string>("hi");
    var c := await Echo<bool>(true);
    Console.WriteLine(a.ToString());
    Console.WriteLine(b);
    Console.WriteLine(c.ToString().ToLower());
    return 0;
  end Run;

  public static method Main()
    var r := Run().Result;
  end Main;
end Program;
