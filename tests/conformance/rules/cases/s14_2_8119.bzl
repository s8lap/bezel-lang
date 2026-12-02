//! case: s14_2_8119
//! doc: spec
//! section: 14.2
//! title: Math.Min, Max and Clamp over enum operands of an enum listing IComparable<Pri> run
//! rule: `enum Priority: IComparable<Priority>` satisfies `where T: IComparable<T>` exactly as a record would
//! cites: 14.2, 10.5
//! expect: run
//! stdout: 0 2 1
module Conf;

public enum Pri: IComparable<Pri>
  Low, Mid, High;
  public method CompareTo(other: Pri): int => int(this) - int(other);
end Pri;

public class Program
  public static method Main(): int
    var a := Pri.High;
    var b := Pri.Low;
    Console.WriteLine(int(Math.Min(a, b)).ToString() + " " + int(Math.Max(a, Pri.Mid)).ToString() + " " + int(Math.Clamp(a, b, Pri.Mid)).ToString());
    return 0;
  end Main;
end Program;
