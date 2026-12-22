//! case: s30_10_0016
//! doc: spec
//! section: 30.10
//! title: an owning WhenAll waits for a laggard and disposes its result before it fails
//! rule: a failure never stops the aggregate early, so no input is disposed unsettled ... every other input is disposed, and with it whatever result or fault instance it owns
//! cites: 30.10
//! expect: run
//! stdout: faulting
//!   produced 3
//!   dispose 3
//!   caught boom
//! issue: 7429
module Conf;

public class Item
  public Tag: int;
  public constructor(t: int)
    this.Tag := t;
  end constructor;
  destructor Console.WriteLine($"dispose {this.Tag}"); end destructor;
end Item;

public class Program
  public static async method FailAsync(): OwningTask<Item>
    await Task.Delay(10);
    Console.WriteLine("faulting");
    throw new InvalidOperationException("boom");
  end FailAsync;

  public static async method MakeAsync(n: int): OwningTask<Item>
    await Task.Delay(300);
    Console.WriteLine($"produced {n}");
    return new Item(n);
  end MakeAsync;

  public static async method Main(): Task
    var pending := new OwningArray<OwningTask<Item>>();
    pending.Add(FailAsync());
    pending.Add(MakeAsync(3));
    try
      using var items := await Task.WhenAll(move pending);
      Console.WriteLine(items.Count);
    catch
      var ex: InvalidOperationException => Console.WriteLine($"caught {ex.Message}")
    end try;
  end Main;
end Program;
