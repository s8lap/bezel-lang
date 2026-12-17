//! case: s19_3_8502
//! doc: spec
//! section: 19.3
//! title: a conditionally reassigned function-typed case binding stays valid after the array is cleared
//! rule: for runtime-managed scrutinees (`string`, function values), the binding is a shared reference
//! cites: 19.3, 28.9
//! expect: run
//! stdout: 19900
//! issue: 10758
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
type Fn := () -> int;

public class H
  public cb: Fn;
  public constructor(k: int)
    this.cb := lambda() => k;
  end constructor;
end H;

public class Program
  static method Fill(d: Array<Fn>, k: int)
    var h := new H(k);
    d.Add(h.cb);
  end Fill;
  static method Mk(k: int): Fn
    return lambda() => k;
  end Mk;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Fn>();
      Program.Fill(a, i);
      case a[0] of var g => do
        if (i / 2) * 2 = i then
          g := lambda() => i;
        end if;
        a.Clear();
        t := t + g();
      end end case;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
