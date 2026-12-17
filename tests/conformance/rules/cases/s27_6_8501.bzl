//! case: s27_6_8501
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a value-shaped receiver reads the value the receiver held at formation
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 3.6, 9.7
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
  public method Make(): Holder
    var p := new Pt(5);
    var f := p.Val;
    p := new Pt(9);
    return new Holder(f);
  end Make;
end H;

public class Program
  public static method Main()
    var h := new H();
    Console.WriteLine(h.Make().f());
  end Main;
end Program;
