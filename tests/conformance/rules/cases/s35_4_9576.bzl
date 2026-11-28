//! case: s35_4_9576
//! doc: spec
//! section: 35.4
//! title: a value-like choice stored by a catch arm from a record local outlives the record
//! rule: A value-like choice is an ordinary copyable value type.
//! cites: 15.3, 28.9
//! expect: run
//! output: 171
//!   681
//! issue: 9719
//! notes: Harvested from the #9719 review (r43-rev-c193ff-9719, probe g26). A copy of a
//!   value-like choice stored out of a record local's field must stay valid after the
//!   record's scope ends: a spec-correct program prints the stored copy's text, and a
//!   premature release of the choice's string payload with the record shows as a crash or a
//!   wrong length (the string churn after the loop makes a freed block reusable). Hand
//!   trace: T(i) throws, and stores the copy, when i is a multiple of 7: 29 values in
//!   0..199, so total counts the other 171. After T(i) the sink holds Circle(0) never (T(0)
//!   throws first) but Named(p<j>) for j the largest multiple of 7 <= i: j = 0 and 7 give 2
//!   characters for 14 passes each (28), j = 14 .. 98 are 13 values x 7 passes x 3
//!   characters (273), j = 105 .. 196 are 13 values x 7 passes plus the last 4 passes (95) x
//!   4 characters (380): 28 + 273 + 380 = 681.
module Conf;

public choice Shape
  Circle(r: int),
  Named(n: string);
end Shape;

public record RW(sh: Shape, k: int);

public class Sink
  public property Keep: Shape := Shape.Circle(0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Nm(s: Shape): string => (case s of Named(n) => n, Circle(r) => r.ToString());

  public static method Churn(): int
    var t := 0;
    for var q in 0 ..< 60 do
      var s := "zzzz" + q.ToString();
      t := t + s.Length;
    end;
    return t;
  end Churn;

  public static method T(i: int): int
    var w := new RW(Shape.Named("p" + i.ToString()), 1);
    var res := 0;
    try
      if i mod 7 = 0 then throw new InvalidOperationException("x"); end;
      res := w.k;
    catch
      InvalidOperationException => do Program.K.Keep := w.sh; end
    end try;
    return res;
  end T;

  public static method Main()
    var total := 0;
    var acc := 0;
    for var i in 0 ..< 200 do
      total := total + Program.T(i);
      acc := acc + Program.Nm(Program.K.Keep).Length;
    end;
    var junk := Program.Churn();
    Console.WriteLine(total);
    Console.WriteLine(acc);
  end Main;
end Program;
