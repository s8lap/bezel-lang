//! case: s3_2_9752
//! doc: spec
//! section: 3.2
//! title: a record argument forwarded by value through a three-module chain keeps its value
//! rule: A **value type** is copied on assignment; each variable holds an independent value.
//!   Records, enums, choices
//! cites: 3.2, 2.5
//! expect: run
//! stdout: 6800
module App;
import LibA;
import LibB;

public class Holder
  public f: Tag := new Tag("");

  public method ReadF(): int => f.n.Length;
end Holder;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
      using var h2 := new Holder();
      do
        var a := new Tag("a" + (i + 1000).ToString());
        h.f := B.Fwd(a);
        var b := new Tag("bb" + (i + 1000).ToString());
        total := total + B.ReadVia(b);
        var c := new Tag("ccc" + (i + 1000).ToString());
        var d := new Tag("dddd" + (i + 1000).ToString());
        h2.f := B.FwdTwice(c, d);
        var e := new Tag("e" + (i + 1000).ToString());
        total := total + A.Len(e) + B.ReadVia(e) + A.Len(e);
      end;
      total := total + h.ReadF() + h2.ReadF();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
