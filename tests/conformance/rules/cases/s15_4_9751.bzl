//! case: s15_4_9751
//! doc: spec
//! section: 15.4
//! title: an owning literal naming owned locals, assigned to an outer collection, consumes them
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.1
//! expect: run
//! stdout: 300
//! notes: arr is a plain var because it is reassigned (using var cannot be reassigned, 28.10); the
//!   auto-drop warning at its scope end is not the rule under test.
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
    var acc := 0;
    for var i in 0 ..< 100 do
      var p := new Pt(1);
      var q := new Pt(2);
      arr := [p];
      acc := acc + arr[0].v;
      arr := [q];
      acc := acc + arr[0].v;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
