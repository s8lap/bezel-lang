//! case: s28_3_6_9717
//! doc: spec
//! section: 28.3.6
//! title: fresh queries composed over an IEnumerable or Array parameter are admitted returns
//! rule: a forwarded mint-announcing call result
//! cites: 28.3.6, 28.3.5, 29.4
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe a02). Each return is a fresh query
//!   frame (Where, Select, OrderBy) over a parameter, including a two-path `if`, and a bound lazy
//!   query passed back in. Admitting twin of s28_3_6_9712: the parameter itself is not returned.
//!   Expected counters: Evens 2, Big 3, Dbl first 6, Srt first 1, Pick 2 and 1.
module Conf;

public class Program
  public static method IsEven(x: int): bool => x mod 2 = 0;

  public static method Evens(xs: Array<int>): IEnumerable<int> => xs.Where(IsEven);

  public static method Big(seq: IEnumerable<int>): IEnumerable<int> => seq.Where(lambda(x) => x > 1);

  public static method Dbl(seq: IEnumerable<int>): IEnumerable<int> => seq.Select(lambda(x) => x * 2);

  public static method Srt(seq: IEnumerable<int>): IEnumerable<int> => seq.OrderBy(lambda(x) => x);

  public static method Pick(xs: Array<int>, f: bool): IEnumerable<int>
    if f then
      return xs.Where(lambda(x) => x > 2);
    end if;
    return xs.Where(lambda(x) => x < 2);
  end Pick;

  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [3, 1, 4, 2];
      if Evens(xs).Count() <> 2 then bad += 1; end if;
      if Big(xs).Count() <> 3 then bad += 1; end if;
      if Dbl(xs).First() <> 6 then bad += 1; end if;
      if Srt(xs).First() <> 1 then bad += 1; end if;
      if Pick(xs, true).Count() <> 2 then bad += 1; end if;
      if Pick(xs, false).Count() <> 1 then bad += 1; end if;
      var s := xs.Where(lambda(x) => x > 0);
      if Big(s).Count() <> 3 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
