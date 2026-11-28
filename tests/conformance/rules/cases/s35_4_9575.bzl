//! case: s35_4_9575
//! doc: spec
//! section: 35.4
//! title: a value-like choice stored from a record local in another method outlives that method's
//!   frame
//! rule: A value-like choice is an ordinary copyable value type.
//! cites: 15.3, 28.9
//! expect: run
//! output: 200
//!   4
//! issue: 9719
//! notes: Harvested from the #9719 review (r43-rev-c193ff-9719, probe g23). A copy of a
//!   value-like choice stored out of a record local's field must stay valid after the
//!   record's scope ends: a spec-correct program prints the stored copy's text, and a
//!   premature release of the choice's string payload with the record shows as a crash or a
//!   wrong length (the string churn after the loop makes a freed block reusable). Hand
//!   trace: total is 200 (k = 1 per pass); the last Inner(199) stores Named("q199"): 4. The
//!   two locals both named w are in different methods.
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

  public static method Inner(i: int)
    var w := new RW(Shape.Named("q" + i.ToString()), 1);
    Program.K.Keep := w.sh;
  end Inner;

  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      var w := new RW(Shape.Named("p" + i.ToString()), 1);
      total := total + w.k;
      Program.Inner(i);
    end;
    var junk := Program.Churn();
    Console.WriteLine(total);
    Console.WriteLine(Program.Nm(Program.K.Keep).Length);
  end Main;
end Program;
