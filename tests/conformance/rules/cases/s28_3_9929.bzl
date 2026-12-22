//! case: s28_3_9929
//! doc: spec
//! section: 28.3
//! title: move of a user getter read in an expression-bodied lambda with an owned return is rejected
//! rule: accessor read faces are lend-only; transfer-out is a method — a getter never transfers ownership out
//! cites: 23.5, 28.8.1
//! expect: reject
//! diagnostic: property
//! issue: 11054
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
    var f: () -> owned I := lambda() => move k.G;
    using var x := f();
    return 0;
  end Main;
end Program;
