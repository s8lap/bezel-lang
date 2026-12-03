//! case: s28_9_7805
//! doc: spec
//! section: 28.9
//! title: a string held in a local copied from a type-parameter source into an Object field stays valid
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9
//! expect: run
//! stdout: 290
module Conf;

public class OH
  public O: Object := 0;
  public P: Object? := null;
  public constructor() end constructor;
end OH;

class Program
  public static method Grab<T>(h: OH, l: Array<T>): int
    var loc := l[0];
    h.O := loc;
    return 0;
  end Grab;
  public static method Main(): int
    var acc := 0;
    using var hs := new OwningArray<OH>();
    for var i in 0..<100 do
      var arr := new Array<string>();
      arr.Add("p" + i.ToString());
      var h := new OH();
      acc := acc + Grab<string>(h, arr);
      hs.Add(move h);
    end for;
    for var e in hs do acc := acc + e.O.ToString().Length; end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
