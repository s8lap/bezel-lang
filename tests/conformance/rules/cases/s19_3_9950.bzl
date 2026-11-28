//! case: s19_3_9950
//! doc: spec
//! section: 19.3
//! title: a non-escaping lambda over a string arm binding of a choice method's own scrutinee is admitted
//! rule: for runtime-managed scrutinees (`string`, function values), the binding is a shared reference
//! cites: 19.3, 27.5, 28.9
//! expect: run
//! stdout: 1000
//! issue: 9720
//! notes: Harvested from the #9720 review (r43-rev-c183-9720, n_this_nonesc). Each string is 5 characters
//!   (p1000..p1199), so 200 calls sum to 1000. The binding n is a shared reference to the scrutinee's
//!   string; the non-escaping lambda holds it for its own life and the frame releases its reference
//!   once. Base aborts on this shape.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Len(): int
    var k := 0;
    case this of
      Named(n) => do var g := lambda() => n.Length; k := g(); end,
      Circle(r) => k := r
    end case;
    return k;
  end Len;
end Shape;

public class Program
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      var sh := Shape.Named("p" + (i + 1000).ToString());
      total := total + sh.Len();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
