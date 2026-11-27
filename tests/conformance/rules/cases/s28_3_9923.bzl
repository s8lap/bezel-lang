//! case: s28_3_9923
//! doc: spec
//! section: 28.3
//! title: a factory that stores its minted string in a field keeps it valid after discarded results,
//!   200x
//! rule: is reclaimed automatically once the expression that produced it is finished with it
//! cites: 28.3.11, 21.9, 28.9
//! expect: run
//! output: keptstr
//!   p199
//! notes: Harvested from the #9517 review (r43-rev-m213-9517, probe n_risky). Mk stores the string it
//!   mints in this.Last and also builds a record from it, so the discarded record result must not take
//!   the stored string with it. Mk2 and Pass3 reuse existing strings, conditional arms pick a literal
//!   or the live local keep, and the discards in every position leave keep and the field readable: the
//!   program prints keptstr and then p199, the last value stored.
module Conf;

public record N(s: string, n: int);

public class Cache
  public Last: string := "init" + "x";

  public method Mk(k: int): N
    var s := "p" + k.ToString();
    this.Last := s;
    return new N(s, 1);
  end Mk;

  public method Mk2(k: int): N
    var s := this.Last;
    return new N(s, 1);
  end Mk2;
end Cache;

public class Program
  public static method Pass3(s: string): N
    var t := s;
    return new N(t, 1);
  end Pass3;

  public static method Main()
    var c := new Cache();
    var keep := "kept" + "str";
    var i := 0;
    var flag := true;
    while i < 200 do
      c.Mk(i);
      _ := c.Mk(i);
      c.Mk2(i);
      _ := c.Mk2(i);
      Pass3(keep);
      _ := Pass3(keep);
      new N((if flag then "lit" else keep), 1);
      _ := new N((if flag then "lit" else keep), 1);
      new N((if flag then "lit" + i.ToString() else keep), 1);
      new N(keep.Trim(), 1);
      _ := new N(keep + "", 1);
      new N(c.Last, 1);
      new N(c.Last + "z", 1);
      i := i + 1;
    end while;
    Console.WriteLine(keep);
    Console.WriteLine(c.Last);
  end Main;
end Program;
