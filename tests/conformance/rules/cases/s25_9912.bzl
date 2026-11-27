//! case: s25_9912
//! doc: spec
//! section: 25
//! title: a unary record operator called through a static helper returns the operand's length
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9587 review (r43-rev-m248-9587, probe unary_op_ro).
//!   User-defined operators on a record whose operands are read through `operator` chains; the
//!   oracle is the printed total and no crash. `-a` is the operator returning a.n.Length = 5: 1000.
module Conf;

public record Tag(n: string)
  public static method operator -(a: Tag): int => a.n.Length;
  public static method Measure(a: Tag): int => -a;
end Tag;
public class Program
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      do
        var s := new Tag("p" + (i + 1000).ToString());
        total := total + Tag.Measure(s);
      end;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
