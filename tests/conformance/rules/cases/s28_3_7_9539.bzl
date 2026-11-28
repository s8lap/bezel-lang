//! case: s28_3_7_9539
//! doc: spec
//! section: 28.3.7
//! title: the borrow recipient of OwningDictionary.TryGetValue is read and aliased without a move
//! rule: Reading an owned local in a borrowing position leaves `x` unchanged
//! cites: 28.3.7, 28.3.4, 22.6
//! expect: run
//! stdout: 6
//! issue: 9734
//! notes: Harvested from the #9734 review (probe l1_legit_reads; base-green accepting twin of s28_3_7_9531). Only `move` of a borrow is an error; reading it and
//!   binding an alias are borrowing positions. 3 + 3 = 6.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var sum := 0;
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b: Pt? := null;
    if d.TryGetValue("k", out b) then
      sum += b!.v;
      var c := b!;
      sum += c.v;
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
