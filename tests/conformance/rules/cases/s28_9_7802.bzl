//! case: s28_9_7802
//! doc: spec
//! section: 28.9
//! title: a positional record stored through a type-parameter source into an Object field renders as written
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9
//! expect: run
//! stdout: 1490
module Conf;

public class OH
  public O: Object := 0;
  public P: Object? := null;
  public constructor() end constructor;
end OH;
record Pt(X: int, Y: int);

class Program
  public static method Grab<T>(h: OH, l: Array<T>): int
    h.O := l[0];
    return 0;
  end Grab;
  public static method Main(): int
    var acc := 0;
    using var hs := new OwningArray<OH>();
    for var i in 0..<100 do
      var arr := new Array<Pt>();
      arr.Add(new Pt(i, 2));
      var h := new OH();
      acc := acc + Grab<Pt>(h, arr);
      hs.Add(move h);
    end for;
    for var e in hs do acc := acc + e.O.ToString().Length; end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
