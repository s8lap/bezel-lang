//! case: s27_6_9971
//! doc: spec
//! section: 27.6
//! title: a generic method reference result used as statement, operand, argument and element is released
//!   once
//! rule: A method reference over a **generic method** — one declaring type parameters of its own — names
//!   its type arguments on the member name
//! cites: 27.6, 14.1, 28.9
//! expect: run
//! stdout: 3160
//! issue: 9721
//! notes: Harvested from the #9721 review (r43-rev-c186-9721, p5_stmt_and_concat). Per iteration with L
//!   the length of s: the concatenation is 2L, Take is L, the member access is L, the literal has 2
//!   elements, so 4L + 2; 4 * 690 + 2 * 200 = 3160.
module Conf;

public class Program
  public static method Id<T>(p: T): T
    return p;
  end Id;
  public static method Take(s: string): int
    return s.Length;
  end Take;
  public static method Main()
    var t := 0;
    for var j in 0..<200 do
      var s := "v" + j.ToString();
      var f: (string) -> string := Program.Id<string>;
      _ := f(s);
      var c := f(s) + f(s);
      t := t + c.Length;
      t := t + Program.Take(f(s));
      t := t + f(s).Length;
      var l: Array<string> := [f(s), f(s)];
      t := t + l.Count;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
