//! case: s28_3_9751
//! doc: spec
//! section: 28.3
//! title: an owned local named twice in one owning literal assigned to a collection is read after its move
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3, 15.4
//! expect: reject
//! diagnostic: already moved out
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
    var p := new Pt(3);
    arr := [p, p];
    Console.WriteLine(arr.Count);
  end Main;
end Program;
