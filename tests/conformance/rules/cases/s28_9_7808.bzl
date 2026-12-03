//! case: s28_9_7808
//! doc: spec
//! section: 28.9
//! title: an int boxed into an Array<Object> through a formal renders as added (#10185 control)
//! rule: a boxed value is an immutable shared reference
//! cites: 28.9
//! expect: run
//! stdout: 490
module Conf;

class Program
  public static method Put(x: int, l: Array<Object>): int
    l.Add(x);
    return 0;
  end Put;
  public static method Main(): int
    var acc := 0;
    var arr := new Array<Object>();
    for var i in 0..<200 do
      acc := acc + Put(i, arr);
    end for;
    for var e in arr do acc := acc + e.ToString().Length; end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
