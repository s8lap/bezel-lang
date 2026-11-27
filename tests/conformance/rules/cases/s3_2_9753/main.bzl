//! case: s3_2_9753
//! doc: spec
//! section: 3.2
//! title: an imported overload set taking a record by value selects per argument shape and returns copies
//! rule: A **value type** is copied on assignment; each variable holds an independent value.
//!   Records, enums, choices
//! cites: 3.2, 2.5
//! expect: run
//! stdout: 4800
module App;
import LibO2;

public class Holder
  public f: Tag := new Tag("");

  public method ReadF(): int => f.n.Length;
end Holder;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      using var h1 := new Holder();
      using var h2 := new Holder();
      do
        var a := new Tag("a" + (i + 1000).ToString());
        total := total + O.M(a, 1);
        h1.f := O.M(a);
        var o := new Other("oo" + (i + 1000).ToString());
        total := total + O.M(o);
        var b := new Tag("bbb" + (i + 1000).ToString());
        h2.f := O.M(2, b);
      end;
      total := total + h1.ReadF() + h2.ReadF();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
