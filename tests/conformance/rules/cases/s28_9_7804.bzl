//! case: s28_9_7804
//! doc: spec
//! section: 28.9
//! title: a string stored into Object fields inside a generic class method stays valid (#10202)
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

public class Holder<T>
  public H: OH;
  public constructor(h: OH) this.H := h; end constructor;
  public method Put(l: Array<T>): int
    this.H.O := l[0];
    this.H.P := l[l.Count - 1];
    return 0;
  end Put;
end Holder;

class Program
  public static method Main(): int
    var acc := 0;
    using var hs := new OwningArray<OH>();
    for var i in 0..<100 do
      var arr := new Array<string>();
      arr.Add("p" + i.ToString());
      var h := new OH();
      var g := new Holder<string>(h);
      acc := acc + g.Put(arr);
      hs.Add(move h);
    end for;
    for var e in hs do acc := acc + e.O.ToString().Length + e.P!.ToString().Length; end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
