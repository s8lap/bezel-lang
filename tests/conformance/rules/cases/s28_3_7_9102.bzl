//! case: s28_3_7_9102
//! doc: spec
//! section: 28.3.7
//! title: a lambda out write into one local does not make a move of a different owned local a move of a borrow
//! rule: adopts owned state from the marked transfer
//! cites: 27.5, 28.3.8
//! expect: run
//! output: 7
//!   3
//! notes: Harvested from the #9795 review (r43-rev-c275-9795, probe v5). The lambda writes the captured
//!   plain local c, not b. b is an owned local that is neither assigned by the lambda nor captured, so
//!   `using var y := move b` is an ordinary marked transfer and the program is accepted. y.v is 7 and c
//!   reads the dictionary's element 3.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b := new Pt(7);
    var c: Pt? := null;
    var f := lambda() => d.TryGetValue("k", out c);
    var ok := f();
    using var y := move b;
    Console.WriteLine(y.v.ToString());
    Console.WriteLine(c!.v.ToString());
    return 0;
  end Main;
end Program;
