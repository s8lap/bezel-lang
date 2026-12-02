//! case: s14_5_6410
//! doc: spec
//! section: 14.5
//! title: Math.Min over an int constant beside a record operand is an inference disagreement
//! rule: All bindings a type parameter receives — across arguments, lambda returns, and the target — must be the **same type**.
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: must agree
module Conf;

public record R(K: int): IComparable<R>
  public method CompareTo(other: R): int => this.K - other.K;
end R;

public class Program
  public static method Main(): int
    var a := new R(3);
    Console.WriteLine(Math.Min(2, a).K.ToString());
    return 0;
  end Main;
end Program;
