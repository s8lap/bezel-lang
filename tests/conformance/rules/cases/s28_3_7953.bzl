//! case: s28_3_7953
//! doc: spec
//! section: 28.3
//! title: a stored borrow read and cleared before its source dies is admitted at the call and reads the source
//! rule: A non-`owned` argument position is a borrowing use whatever the callee's body does with the parameter
//! cites: 28.3, 28.11
//! expect: run
//! stdout: 19900
module Conf;

public class Box
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
end Box;

public class Program
  public static method Put(x: Box, l: Array<Box>): int
    l.Add(x);
    return 0;
  end Put;

  public static method Main(): int
    var acc := 0;
    var arr := new Array<Box>();
    for var i in 0..<200 do
      var b := new Box(i);
      acc := acc + Put(b, arr);
      acc := acc + arr[0].V;
      arr.Clear();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
