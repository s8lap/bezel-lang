//! case: s28_3_8_8504
//! doc: spec
//! section: 28.3.8
//! title: a method reference over a member of a borrow-bearing receiver is rejected at a record component
//! rule: A component whose declared type is a function type admits only a capture-free function value
//! cites: 9.7, 9.4, 27.6, 28.3.8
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

public record Holder(f: Fn);

public class H
  public owned cell: Cell;

  public constructor()
    this.cell := new Cell(5);
  end constructor;

  public method Make(): Holder
    return new Holder(this.cell.Val);
  end Make;
end H;

public class Program
  public static method Main()
    using var h := new H();
    Console.WriteLine(h.Make().f());
  end Main;
end Program;
