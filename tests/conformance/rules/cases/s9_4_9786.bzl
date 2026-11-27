//! case: s9_4_9786
//! doc: spec
//! section: 9.4
//! title: a member of a generic record that stores this into a generic holder keeps the live string
//! rule: its own bytes, the references it holds included
//! cites: 9.4, 28.9
//! expect: run
//! stdout: 211
//! notes: Harvested from the #9618 review (r43-rev-c163-9618, probe r05_generic_member_stores_this).
//!   The generic spelling of the store-this shape, with T = string. Stash returns K = 1: 200;
//!   Kept!.V is "abcdefgh199" (11 chars): 211. Leak-only on base.
module Conf;

public class Holder<T>
  public Kept: Box<T>? := null;
end Holder;

public record Box<T>(V: T, K: int)
  public method Stash(h: Holder<T>): int
    h.Kept := this;
    return K;
  end Stash;
end Box;

public class Program
  public static method Main()
    using var h := new Holder<string>();
    var total := 0;
    for var i in 0 ..< 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box<string>(s, 1);
      total := total + b.Stash(h);
    end for;
    total := total + h.Kept!.V.Length;
    Console.WriteLine(total);
  end Main;
end Program;
