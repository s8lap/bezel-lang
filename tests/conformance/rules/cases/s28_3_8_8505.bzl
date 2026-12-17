//! case: s28_3_8_8505
//! doc: spec
//! section: 28.3.8
//! title: a method reference over a value-shaped field is capture-free and admitted at a record component
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 9.7, 3.6
//! expect: run
//! stdout: 5
//! issue: 10742
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
type Fn := () -> int;
public record Pt(A: int)
  public method Val(): int => this.A;
end Pt;

public record Holder(f: Fn);

public class H
  public p: Pt := new Pt(5);

  public method Make(): Holder
    return new Holder(this.p.Val);
  end Make;
end H;

public class Program
  public static method Main()
    using var h := new H();
    Console.WriteLine(h.Make().f());
  end Main;
end Program;
