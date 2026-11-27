//! case: s15_4_9752
//! doc: spec
//! section: 15.4
//! title: a literal of two inner-block owned locals assigned to an outer collection outlives the block
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.1
//! expect: run
//! stdout: 15
//! notes: arr is a plain var because it is assigned in an inner block (28.10); the auto-drop
//!   warning is not the rule under test.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Main()
    var arr: OwningArray<Pt> := [];
    do
      var p := new Pt(7);
      var q := new Pt(8);
      arr := [p, q];
    end;
    Console.WriteLine(arr[0].v + arr[1].v);
  end Main;
end Program;
