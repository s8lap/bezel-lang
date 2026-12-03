//! case: s28_3_7952
//! doc: spec
//! section: 28.3
//! title: a callee that stores a plain argument then removes it is admitted and leaves the collection empty
//! rule: A non-`owned` argument position is a borrowing use whatever the callee's body does with the parameter
//! cites: 28.3, 28.11
//! expect: run
//! stdout: 0
module Conf;

public class Box
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
end Box;

public class Program
  public static method PutAndTake(x: Box, l: Array<Object>): int
    l.Add(x);
    l.RemoveAt(l.Count - 1);
    return 0;
  end PutAndTake;

  public static method Main(): int
    var acc := 0;
    var arr := new Array<Object>();
    for var i in 0..<200 do
      var b := new Box(i);
      acc := acc + PutAndTake(b, arr);
    end for;
    Console.WriteLine(arr.Count);
    return 0;
  end Main;
end Program;
