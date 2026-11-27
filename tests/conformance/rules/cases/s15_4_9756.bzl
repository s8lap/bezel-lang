//! case: s15_4_9756
//! doc: spec
//! section: 15.4
//! title: a borrowing-target literal over a non-trivial-dispose local borrows it, leaving it readable
//! rule: must be a borrow whose source satisfies the store rule of
//! cites: 15.4, 28.11
//! expect: run
//! stdout: 400
module Conf;

public class Conn
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;

  destructor
    this.v := 0;
  end destructor;
end Conn;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 100 do
      using var c := new Conn(2);
      var arr: Array<Conn> := [c];
      acc := acc + arr[0].v + c.v;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
