//! case: s7_4_9921
//! doc: spec
//! section: 7.4
//! title: a test on a mutable int? field does not narrow it at Array.RemoveAt
//! rule: It never narrows mutable fields, properties, or `ref` parameters.
//! cites: 7.4, 22.6
//! expect: reject
//! diagnostic: nullable
//! issue: 2625
module Conf;

public class Holder
  public Slot: int?;
  public constructor()
    Slot := 1;
  end constructor;

  public method Drop(a: Array<int>)
    if this.Slot <> null then
      a.RemoveAt(this.Slot);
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
