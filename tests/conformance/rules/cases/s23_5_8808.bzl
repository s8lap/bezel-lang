//! case: s23_5_8808
//! doc: spec
//! section: 23.5
//! title: move of a getter read as an argument of an owned parameter is rejected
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
  public static method Eat(owned r: Res)
    r.Dispose();
  end Eat;
end Sink;

public class Program
  public static method Main(): int
    using var k := new Box();
    Sink.Eat(move k.G);
    return 0;
  end Main;
end Program;
