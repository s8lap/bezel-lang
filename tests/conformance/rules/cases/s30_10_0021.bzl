//! case: s30_10_0021
//! doc: spec
//! section: 30.10
//! title: the owning value-result WhenAll at a class T is rejected
//! rule: At a class or interface T the second form is a compile error ... naming the Pattern B overload (tasks returning `OwningTask<T>`)
//! cites: 30.10
//! expect: reject
//! diagnostic: OwningTask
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
  public static async method FindAsync(): Task<Item>
    await Task.Delay(1);
    return new Item(1);
  end FindAsync;

  public static async method Main(): Task
    var pending := new OwningArray<Task<Item>>();
    pending.Add(FindAsync());
    await Task.WhenAll(move pending);
  end Main;
end Program;
