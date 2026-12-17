//! case: s28_3_8_8502
//! doc: spec
//! section: 28.3.8
//! title: a null-asserted method reference over a value-shaped receiver is capture-free at a record component
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 9.7, 3.6
//! expect: run
//! stdout: 5
//! issue: 10742
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
type Fn := () -> int;
public record Rec(A: int)
  public method Val(): int => this.A;
end Rec;

public record RR(f: Fn);

public class H
  public method T(): int
    var d: Rec? := new Rec(5);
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
