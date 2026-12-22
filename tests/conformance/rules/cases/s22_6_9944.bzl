//! case: s22_6_9944
//! doc: spec
//! section: 22.6
//! title: a literal of fresh objects is ambiguous between the two array overloads, owning one declared first
//! rule: Ownership is no part of the test (*`owned` and overload resolution* above):
//!   `Array<Item>` beside `OwningArray<Item>` on `[new Item()]` is ambiguous
//! expect: reject
//! diagnostic: ambiguous
module Conf;
public class Widget
  public constructor() end constructor;
end Widget;
public class Program
  public static method Agg(owned xs: OwningArray<Widget>): int
    return 1;
  end Agg;
  public static method Agg(xs: Array<Widget>): int
    return 2;
  end Agg;
  public static method Main(): int
    Console.WriteLine(Program.Agg([new Widget()]));
    return 0;
  end Main;
end Program;
