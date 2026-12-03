//! case: s28_9_7806
//! doc: spec
//! section: 28.9
//! title: a string formal added and inserted into an Array<Object> and used afterwards stays valid (#10185)
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9
//! expect: run
//! stdout: 3450
module Conf;

class Program
  public static method Put(x: string, l: Array<Object>): int
    l.Add(x);
    l.Add(x);
    l.Insert(0, x);
    return x.Length;
  end Put;
  public static method Main(): int
    var acc := 0;
    var arr := new Array<Object>();
    for var i in 0..<200 do
      var p := "p" + i.ToString();
      acc := acc + Put(p, arr) + p.Length;
    end for;
    for var e in arr do acc := acc + e.ToString().Length; end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
