//! case: s23_5_8809
//! doc: spec
//! section: 23.5
//! title: return of move over a getter read through an owned return type is rejected
//! rule: accessor read faces are lend-only; transfer-out is a method — a getter never transfers
//!   ownership out
//! cites: 23.5, 28.8
//! expect: reject
//! diagnostic: property
//! issue: 10902
module Conf;

public class Res
end Res;

public class Box
  public owned F: Res := new Res();
  public property G: Res => this.F;
end Box;

public class Sink
  public static method Out(b: Box): owned Res
    return move b.G;
  end Out;
end Sink;

public class Program
  public static method Main(): int
    using var k := new Box();
    using var r := Sink.Out(k);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
