//! case: s27_5_9733
//! doc: spec
//! section: 27.5
//! title: a stored writer closure called repeatedly after its frame returned grows the cell the reader sees
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 250
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe
//!   r07_same_lambda_called_in_loop_writer; calls are sequenced as statements).
module Conf;

public class Holder
  public r: () -> int := lambda() => 0;
  public w: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Make(h: Holder, n: int)
    var s := "a" + n.ToString();
    h.r := lambda() => s.Length;
    h.w := lambda() => do s := "q" + s; return 0; end;
    s := "bb";
  end Make;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var i in 0 ..< 10 do
      Program.Make(h, i);
      for var k in 0 ..< 5 do
        total += h.w();
        total += h.r();
      end for;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
