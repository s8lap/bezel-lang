//! case: l5_1_9911
//! doc: stdlib
//! section: 5.1
//! title: Select to a non-nullable element type makes Max applicable over an Array<Ord?>
//! rule: `Min` and `Max` without a selector are generic over comparable types:
//! cites: 5.1, 14.2, 7.7
//! expect: run
//! stdout: 1
//! notes: Harvested from the #9537 review (r43-rev-m226-9537, probe q12). Accepting twin of s14_2_9924:
//!   after `x ?? Ord.A` the sequence's element type is the non-nullable Ord, so the bound holds. Trace:
//!   elements [B, null] map to [B, A]; Max is B = 1.
module Conf;

public enum Ord: IComparable<Ord>
  A, B, C;
  public method CompareTo(other: Ord): int =>
    (if int(this) < int(other) then -1 elif int(this) > int(other) then 1 else 0);
end Ord;

public class Program
  public static method Main(): int
    using var a := new Array<Ord?>();
    a.Add(Ord.B);
    a.Add(null);
    var m := a.Select(lambda(x) => x ?? Ord.A).Max();
    Console.WriteLine(int(m));
    return 0;
  end Main;
end Program;
