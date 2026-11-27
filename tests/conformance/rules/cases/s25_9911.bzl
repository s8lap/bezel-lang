//! case: s25_9911
//! doc: spec
//! section: 25
//! title: a three-level record operator chain (`+` over `-` over `*`) reads its operands
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25, 28.3
//! expect: run
//! stdout: 5000
//! notes: Harvested from the #9587 review (r43-rev-m248-9587, probe chain2_op_ro).
//!   User-defined operators on a record whose operands are read through `operator` chains; the
//!   oracle is the printed total and no crash. (5*5 - 1) + 1 = 25 per iteration: 5000.
module Conf;

public record Tag(n: string)
  public static method operator *(a: Tag, b: Tag): int => a.n.Length * b.n.Length;
  public static method operator -(a: Tag, b: Tag): int => (a * b) - 1;
  public static method operator +(a: Tag, b: Tag): int => (a - b) + 1;
end Tag;
public class Program
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      do
        var s := new Tag("p" + (i + 1000).ToString());
        var t := new Tag("q" + (i + 2000).ToString());
        total := total + (s + t);
      end;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
