//! case: s28_3_8_8501
//! doc: spec
//! section: 28.3.8
//! title: a null-asserted method reference over a class receiver is rejected at a function-typed component
//! rule: A component whose declared type is a function type admits only a capture-free function value
//! cites: 9.7, 27.6, 28.3.8, 7.8
//! expect: reject
//! diagnostic: capture-bearing
//! issue: 10742
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
type Fn := () -> int;
public class Cell
  public v: int;

  public constructor(x: int)
    this.v := x;
  end constructor;

  public method Val(): int => this.v;
end Cell;

public record RR(f: Fn);

public class H
  public method T(): int
    var d: Cell? := new Cell(5);
    var r := new RR(d!.Val);
    return r.f();
  end T;
end H;

public class Program
  public static method Main()
    var h := new H();
    Console.WriteLine(h.T());
  end Main;
end Program;
