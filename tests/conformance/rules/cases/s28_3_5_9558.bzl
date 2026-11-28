//! case: s28_3_5_9558
//! doc: spec
//! section: 28.3.5
//! title: a `Shared<T>.Get()` borrow used as argument and local, never stored at an owned slot,
//!   is accepted
//! rule: Borrow, source = the receiver
//! cites: 28.3.4, 28.6
//! expect: run
//! stdout: 7
//! issue: 9695
//! notes: Harvested from the #9695 review (r43-rev-c201-9695, probe a3_borrow_use). 28.6 forbids
//!   a borrow only at an owned location; a plain local or a parameter is a legal borrow
//!   holder. The first line printed is 7 (the program prints 7 three times).
module Conf;

public class Widget
  public N: int;

  public constructor()
    N := 7;
  end constructor;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Dup(): owned Widget => new Widget(N);
end Widget;

public class Holder
  private owned r: Widget? := null;

  public constructor()
  end constructor;

  public method Show(w: Widget)
    Console.WriteLine(w.N);
  end Show;

  public method Run()
    using var sh := new Shared<Widget>(new Widget());
    Show(sh.Get());
    var b := sh.Get();
    Show(b);
    var c: Widget? := sh.Get();
    Show(c!);
  end Run;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    h.Run();
  end Main;
end Program;
