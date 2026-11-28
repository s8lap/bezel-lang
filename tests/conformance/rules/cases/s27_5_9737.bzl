//! case: s27_5_9737
//! doc: spec
//! section: 27.5
//! title: instance fields holding a reader and a writer closure share the written cell across method calls
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe
//!   r24_instance_fields_other_method; Use is sequenced as statements).
module Conf;

public class Box
  private ra: () -> int := lambda() => 0;
  private wb: () -> int := lambda() => 0;

  public method Setup(n: int)
    var s := "a" + n.ToString();
    ra := lambda() => s.Length;
    wb := lambda() => do s := "zz" + s; return 0; end;
    s := "bbb" + n.ToString();
  end Setup;

  public method Use(): int
    var x := ra();
    var y := wb();
    var z := ra();
    return x + y + z;
  end Use;

  public method DropReader()
    ra := lambda() => 5;
  end DropReader;
end Box;

public class Program
  public static method Main(): int
    var total := 0;
    var b := new Box();
    for var i in 0 ..< 10 do
      b.Setup(i);
      total += b.Use();
      b.DropReader();
      total += b.Use();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
