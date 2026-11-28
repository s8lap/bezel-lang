//! case: s22_3_9102
//! doc: spec
//! section: 22.3
//! title: a generic method storing a record through a ref parameter, at string and at int
//! rule: the store `n := c` being an ordinary store to the parameter, which lands in the caller's
//!   location whatever that location held meanwhile
//! cites: 22.3, 7.4, 28.9
//! expect: run
//! stdout: 19906
//! notes: Harvested from the #9847 review (r43-rev-c267-9847, probe r18_generic_ref_twice). Mk<T>
//!   assigns its ref parameter twice. At string, the last stored record is RG("p199", 2), which
//!   contributes 4 + 2. At int each pass adds h.v = i, so t = 0 + 1 + ... + 199 = 19900. The line is 4
//!   + 2 + 19900 = 19906.
module Conf;

public record RG<T>(v: T, k: int);

public class Sink
  public KeepG: RG<string> := new RG<string>("", 0);
  public constructor() end constructor;
end Sink;

public class Program
  public static method Mk<T>(v: T, ref r: RG<T>)
    r := new RG<T>(v, 1);
    r := new RG<T>(v, 2);
  end Mk;

  public static method Main(): int
    using var k := new Sink();
    var t := 0;
    for var i in 0 ..< 200 do
      var g := new RG<string>("", 0);
      Mk<string>("p" + i.ToString(), ref g);
      k.KeepG := g;
      var h := new RG<int>(0, 0);
      Mk<int>(i, ref h);
      t := t + h.v;
    end for;
    Console.WriteLine((k.KeepG.v.Length + k.KeepG.k + t).ToString());
    return 0;
  end Main;
end Program;
