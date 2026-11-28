//! case: s22_3_9681
//! doc: spec
//! section: 22.3
//! title: a ref argument that aliases a variable a lambda also writes keeps the sequence of writes
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! output: 190
//! issue: 9785
//! notes: Harvested from the #9785 review (r43-rev-c222-9785, probe e21_ref_arg). Leak-only on the base
//!   (stdout identical): the fix is a release fix, so this row pins the returned string lengths. p is the
//!   'pp' + j string, n = j mod 8, the sum is over j in 0..<100.
module Conf;

public class Program
  public static method Bump(ref r: string)
    r := r + "b";
  end Bump;

  public static method Use(p: string, n: int): string
    var t := p + "x";
    var f := lambda() => do t := t + "r"; end;
    if n > 1 then
      f();
      Bump(ref t);
      f();
      if n = 3 then
        return t;
      end if;
    end if;
    return "e";
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 100 do
      total := total + Use("pp" + j.ToString(), j mod 8).Length;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
