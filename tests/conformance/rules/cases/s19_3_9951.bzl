//! case: s19_3_9951
//! doc: spec
//! section: 19.3
//! title: nested case arms over a choice field, with two string bindings in one lambda, are admitted
//! rule: for runtime-managed scrutinees (`string`, function values), the binding is a shared reference
//! cites: 19.3, 27.5, 28.9
//! expect: run
//! stdout: 2000
//! issue: 9720
//! notes: Harvested from the #9720 review (r43-rev-c183-9720, q_nested). n and m both bind the 5-character
//!   string, so each call returns 10; 200 calls give 2000. Both bindings are shared references the
//!   one lambda holds.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
end Shape;
public record RW(sh: Shape, k: int);

public class Program
  public static method L(t: string): int
    var k := 0;
    var rw := new RW(Shape.Named(t), 1);
    case rw.sh of
      Named(n) => do
        case rw.sh of
          Named(m) => do var g := lambda() => n.Length + m.Length; k := g(); end,
          Circle(r) => k := r
        end case;
      end,
      Circle(r) => k := r
    end case;
    return k;
  end L;
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      var s := "p" + (i + 1000).ToString();
      total := total + Program.L(s);
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
