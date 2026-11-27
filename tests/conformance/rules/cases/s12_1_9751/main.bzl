//! case: s12_1_9751
//! doc: spec
//! section: 12.1
//! title: an importer overrides an imported virtual method and an unsealed override, returning its parameter
//! rule: A method, property, or indexer is non-virtual unless marked `virtual`. To override a
//!   virtual member in a derived class, mark the matching member `override`.
//! cites: 12.1, 2.5
//! expect: run
//! stdout: 4400
module App;
import LibV;

public class D: Base
  public override method M(a: Tag): Tag => a;
end D;

public class E: Open
  public override method M(a: Tag): Tag => a;
end E;

public class F: Mid
end F;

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
      using var h3 := new Holder();
      var x: Base := new D();
      var y: Open := new E();
      var z: Mid := new F();
      do
        var a := new Tag("a" + (i + 1000).ToString());
        h.f := x.M(a);
        var b := new Tag("bb" + (i + 1000).ToString());
        h2.f := y.M(b);
        var c := new Tag("ccc" + (i + 1000).ToString());
        h3.f := z.M(c);
        var d := new Tag("dddd" + (i + 1000).ToString());
        total := total + x.Plain(d);
      end;
      total := total + h.ReadF() + h2.ReadF() + h3.ReadF();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
