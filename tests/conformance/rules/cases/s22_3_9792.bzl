//! case: s22_3_9792
//! doc: spec
//! section: 22.3
//! title: a closure copied out into a property reaches its setter, stored or only called
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 23.3, 28.9
//! expect: run
//! stdout: 3600
//! notes: Harvested from the #9551 review (r43-rev-c159-9551, probe q3). Fn's setter stores the value;
//!   Drop's setter calls it and keeps nothing. Copy-out to an accessor target calls the setter
//!   once (22.3 argument locations). Leak-only on the base.
module Conf;

public class Hold
  public F: () -> int;

  public constructor(n: int)
    this.F := lambda() => n;
  end constructor;
end Hold;

public class P
  private f: () -> int;
  public cnt: int;

  public constructor()
    this.f := lambda() => 1;
  end constructor;

  public property Fn: () -> int
    get => this.f;
    set => this.f := value;
  end Fn;

  public property Drop: () -> int
    get => this.f;
    set => this.cnt := this.cnt + value();
  end Drop;
end P;

public class Program
  public static method Fresh(out x: () -> int)
    x := lambda() => 7;
  end Fresh;

  public static method Borrow(out x: () -> int, src: Hold)
    x := src.F;
  end Borrow;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2);
      var p := new P();
      Program.Fresh(out p.Fn);
      sum := sum + p.Fn();
      Program.Fresh(out p.Drop);
      Program.Borrow(out p.Drop, b);
      sum := sum + p.cnt + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
