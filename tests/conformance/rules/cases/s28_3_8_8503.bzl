//! case: s28_3_8_8503
//! doc: spec
//! section: 28.3.8
//! title: a null-asserted method reference bound to a local and called there is admitted
//! rule: bound to a local, plain `var` or `using var` alike, whose scope does not strictly enclose any source's scope
//! cites: 28.3.8, 27.6, 7.8
//! expect: run
//! stdout: 5
//! issue: 10742
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Cell
  public v: int;

  public constructor(x: int)
    this.v := x;
  end constructor;

  public method Val(): int => this.v;
end Cell;

public class H
  public method T(): int
    var d: Cell? := new Cell(5);
    var f := d!.Val;
    return f();
  end T;
end H;

public class Program
  public static method Main()
    var h := new H();
    Console.WriteLine(h.T());
  end Main;
end Program;
