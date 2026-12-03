//! case: s28_9_7803
//! doc: spec
//! section: 28.9
//! title: a string stored twice into Object fields from a type-parameter source stays valid (#10202)
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9
//! expect: run
//! stdout: 580
module Conf;

public class OH
  public O: Object := 0;
  public P: Object? := null;
  public constructor() end constructor;
end OH;

class Program
  public static method Grab<T>(h: OH, l: Array<T>): int
    h.O := l[0];
    h.O := l[l.Count - 1];
    h.P := l[0];
    return 0;
  end Grab;
  public static method Main(): int
    var acc := 0;
    using var hs := new OwningArray<OH>();
    for var i in 0..<100 do
      var arr := new Array<string>();
      arr.Add("p" + i.ToString());
      arr.Add("q" + i.ToString());
      var h := new OH();
      acc := acc + Grab<string>(h, arr);
      hs.Add(move h);
    end for;
    for var e in hs do acc := acc + e.O.ToString().Length + e.P!.ToString().Length; end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
