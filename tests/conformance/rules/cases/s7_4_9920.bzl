//! case: s7_4_9920
//! doc: spec
//! section: 7.4
//! title: a narrowed readonly int? field is an int at Array.RemoveAt's index parameter
//! rule: A nullable **`readonly`** field — instance or `static` — participates in flow
//!   narrowing
//! cites: 7.4, 22.6
//! expect: run
//! stdout: 2|30
//! issue: 2625
module Conf;

public class Holder
  public readonly Slot: int?;
  public constructor()
    Slot := 1;
  end constructor;

  public method Drop(a: Array<int>)
    if this.Slot <> null then
      a.RemoveAt(this.Slot);
      Console.WriteLine($"{a.Count}|{a[1]}");
    end;
  end Drop;
end Holder;

public class Program
  public static method Main()
    using var a := new Array<int>();
    a.Add(10);
    a.Add(20);
    a.Add(30);
    using var h := new Holder();
    h.Drop(a);
  end Main;
end Program;
