//! case: s30_10_0023
//! doc: spec
//! section: 30.10
//! title: two owning inputs that await one faulted task keep its SupersededChain
//! rule: While the instance is still propagating anywhere, or still bound by an arm that has not been left, re-raising it continues the same raise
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

  public static async method WrapAsync(t: Task): Task
    await t;
  end WrapAsync;

  public static async method Main(): Task
    using var s := SharedAsync();
    var pending := new OwningArray<Task>();
    pending.Add(WrapAsync(s));
    pending.Add(WrapAsync(s));
    try
      await Task.WhenAll(move pending);
    catch
      var e: ExB => Console.WriteLine(e.SupersededChain.Count)
    end try;
  end Main;
end Program;
