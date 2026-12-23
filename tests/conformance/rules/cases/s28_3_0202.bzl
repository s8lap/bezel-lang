//! case: s28_3_0202
//! doc: spec
//! section: 28.3
//! title: a caller keeps a static witness's result as a borrow within its sources' scope
//! rule: A static method that implements a static interface member (§11.8) is read by that member's declared
//!   return and by the parameters the member's row counts, in its body and at every call
//! cites: 28.3.6, 11.8
//! expect: run
//! stdout: 1
//! issue: 5818
module Conf;

public interface IPick<T>
  static method Pick(a: T, b: T): T;
end IPick;

public class Item: IPick<Item>
  public constructor()
  end constructor;

  public static method Pick(a: Item, b: Item): Item => a;

  public method Size(): int => 1;
end Item;

public class Program
  public static method Main()
    using var a := new Item();
    using var b := new Item();
    var r := Item.Pick(a, b);
    Console.WriteLine(r.Size());
  end Main;
end Program;
