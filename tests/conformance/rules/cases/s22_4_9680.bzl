//! case: s22_4_9680
//! doc: spec
//! section: 22.4
//! title: a string bound by an inline out var and written by two lambdas keeps both lambdas' writes
//! rule: The variable's scope is the enclosing block, from the call onward.
//! cites: 22.4, 27.5, 28.9
//! expect: run
//! output: 449
//! issue: 9785
//! notes: Harvested from the #9785 review (r43-rev-c222-9785, probe e10_outvar_two_lambdas). Leak-only on the
//!   base (stdout identical): the fix is a release fix, so this row pins the returned string lengths. p
//!   is the 'pp' + j string, n = j mod 8, the sum is over j in 0..<100.
module Conf;

public class Program
  public static method Get(p: string, out r: string): bool
    r := p + "o";
    return true;
  end Get;

  public static method Use(p: string, n: int): string
    if Get(p, out var t) then
      var f := lambda() => do t := p + "L"; end;
      var g := lambda() => do t := t + "G"; end;
      if n > 1 then
        f(); g();
        if n = 3 then
          return t;
        end if;
      end if;
      g();
      if n = 1 then
        return t;
      end if;
    end if;
    return "none";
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
