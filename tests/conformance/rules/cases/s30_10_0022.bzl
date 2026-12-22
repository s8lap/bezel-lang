//! case: s30_10_0022
//! doc: spec
//! section: 30.10
//! title: an owning aggregate's re-raise delivers the input's SupersededChain
//! rule: where the input's own body raised the fault and no raise of it has ended, it continues that raise and a `SupersededChain` the body recorded is delivered whole
//! cites: 30.10, 31.2
//! expect: run
//! stdout: 1
//! issue: 7429
module Conf;

public class ExA : Exception
  public constructor(m: string)
    base(m);
  end constructor;
end ExA;

public class ExB : Exception
  public constructor(m: string)
    base(m);
  end constructor;
end ExB;

public class Program
  public static async method SharedAsync(): Task
    await Task.Delay(1);
    try
      throw new ExA("a");
    finally
      throw new ExB("b");
    end try;
  end SharedAsync;

  public static async method Main(): Task
    var pending := new OwningArray<Task>();
    pending.Add(SharedAsync());
    try
      await Task.WhenAll(move pending);
    catch
      var e: ExB => Console.WriteLine(e.SupersededChain.Count)
    end try;
  end Main;
end Program;
