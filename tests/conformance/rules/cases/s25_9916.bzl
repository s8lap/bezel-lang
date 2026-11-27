//! case: s25_9916
//! doc: spec
//! section: 25
//! title: a choice operator storing its payload-bearing operand in a static holder leaves it valid
//! rule: Operators are declared as `public static` methods using the `operator` keyword
//! cites: 25, 35
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9587 review (r43-rev-m248-9587, probe m2_choice_store (escape
//!   direction)). User-defined operators on a record whose operands are read through `operator`
//!   chains; the oracle is the printed total and no crash. Records, enums, choices and classes may
//!   all overload operators (spec 25). `+` = (a - b) + 1 = 2; `-` stores a (Named of length 5);
//!   ReadF reads 5: 7 per iteration, 1400.
module Conf;

public choice Shape Named(s: string), Empty;
  public static method operator -(a: Shape, b: Shape): int
    Store.The.SetS(a);
    return 1;
  end operator -;
  public static method operator +(a: Shape, b: Shape): int => (a - b) + 1;
end Shape;
public class Holder
  public _f: Shape := Shape.Empty;
  public method ReadF(): int => (case _f of Named(s) => s.Length, Empty => 0);
  public method SetS(t: Shape) => _f := t;
end Holder;
public class Store
  public static readonly The: Holder := new Holder();
end Store;
public class Program
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      do
        var s := Shape.Named("p" + (i + 1000).ToString());
        var t := Shape.Named("q" + (i + 2000).ToString());
        total := total + (s + t);
      end;
      total := total + Store.The.ReadF();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
