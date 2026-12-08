//! case: s27_5_5608
//! doc: spec
//! section: 27.5
//! title: a lambda assigning a captured function parameter changes what a lambda
//!   created earlier calls
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 28.9
//! expect: run
//! output: 1286
//! issue: 9543
//! notes: M: r (when k > 100) adds len(p()) = len("b" + j); w() sets p := q inside
//!   the lambda and returns 1; r2() = len(p()) = len("c" + j) after the
//!   assignment. lengths: 2 for j<10, 3 for j<100, 4 for j<200. Total = sum
//!   over j of ((len b_j if j > 100) + 1 + len c_j) = 1286.
module P;
public class Program
  public static method M(p: () -> string, q: () -> string, k: int): int
    var t := 0;
    if k > 100 then
      var r := lambda(): int => p().Length;
      t := t + r();
    end;
    var w := lambda(): int => do p := q; return 1; end;
    var r2 := lambda(): int => p().Length;
    t := t + w();
    return t + r2();
  end M;
  public static method Run(): int
    var t := 0;
    for var j in 0..<200 do
      var bb := $"b{j}"; var cc := $"c{j}";
      t := t + Program.M(lambda(): string => bb, lambda(): string => cc, j);
    end;
    return t;
  end Run;
  public static method Main(): int
    Console.WriteLine(Program.Run());
    return 0;
  end Main;
end Program;
