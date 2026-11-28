//! case: s27_5_9739
//! doc: spec
//! section: 27.5
//! title: a returned reader closure and a stored writer closure share one written cell
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 110
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe
//!   r26_returned_closure_with_field_writer; calls are sequenced as statements).
module Conf;

public class Holder
  public w: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Make(h: Holder, n: int): () -> int
    var s := "a" + n.ToString();
    var f: () -> int := lambda() => s.Length;
    h.w := lambda() => do s := s + "q"; return 0; end;
    s := "bb" + n.ToString();
    return f;
  end Make;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var i in 0 ..< 10 do
      var f := Program.Make(h, i);
      total += f();
      total += h.w();
      total += f();
      h.w := lambda() => 3;
      total += f();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
