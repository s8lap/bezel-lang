//! case: s3_2_9751
//! doc: spec
//! section: 3.2
//! title: a record passed by value to imported static and instance methods that return one argument
//! rule: A **value type** is copied on assignment; each variable holds an independent value.
//!   Records, enums, choices
//! cites: 3.2, 2.5
//! expect: run
//! stdout: 5200
module App;
import LibP;

public class Holder
  public f: Tag := new Tag("");

  public method ReadF(): int => f.n.Length;
end Holder;

public class Program
  public static method Main()
    var total := 0;
    var kk := new K();
    for var i in 0 ..< 200 do
      using var h1 := new Holder();
      using var h2 := new Holder();
      using var h3 := new Holder();
      using var h4 := new Holder();
      do
        var a := new Tag("a" + (i + 1000).ToString());
        var b := new Tag("bb" + (i + 1000).ToString());
        h1.f := K.SecondKept(a, b);
        var c := new Tag("ccc" + (i + 1000).ToString());
        var d := new Tag("dddd" + (i + 1000).ToString());
        h2.f := K.FirstKept(c, d);
        var e := new Tag("e" + (i + 1000).ToString());
        var g := new Tag("ff" + (i + 1000).ToString());
        h3.f := kk.ISecondKept(1, e, g);
        var p := new Tag("ggg" + (i + 1000).ToString());
        var q := new Tag("jjjj" + (i + 1000).ToString());
        h4.f := kk.IFirstKept(p, 1, q);
      end;
      total := total + h1.ReadF() + h2.ReadF() + h3.ReadF() + h4.ReadF();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
