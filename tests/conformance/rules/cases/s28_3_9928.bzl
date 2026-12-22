//! case: s28_3_9928
//! doc: spec
//! section: 28.3
//! title: Dispose on a move of a getter read is rejected
//! rule: accessor read faces are lend-only; transfer-out is a method — a getter never transfers ownership out
//! cites: 23.5, 28.8.1
//! expect: reject
//! diagnostic: property
//! issue: 11055
module Conf;

public class I: IDisposable
  public N: int := 7;
  destructor
    Console.WriteLine("disposed");
  end;
end I;
public class Keeper
  public owned F: I := new I();
  public property G: I
    get => this.F;
  end G;
end Keeper;
public class Program
  public static method Main(): int
    using var k := new Keeper();
    (move k.G).Dispose();
    return 0;
  end Main;
end Program;
