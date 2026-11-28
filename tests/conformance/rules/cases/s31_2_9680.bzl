//! case: s31_2_9680
//! doc: spec
//! section: 31.2
//! title: a lambda-written string inside try/catch/finally is returned on the return and fall-through edges
//! rule: `finally` runs whether the protected block completed normally, was exited by an exception (caught or uncaught), or was exited by `return`
//! cites: 31.2, 27.5, 28.9
//! expect: run
//! output: 651
//! issue: 9785
//! notes: Harvested from the #9785 review (r43-rev-c222-9785, probe e8_try_finally). Leak-only on the base
//!   (stdout identical): the fix is a release fix, so this row pins the returned string lengths. p is the
//!   'pp' + j string, n = j mod 8, the sum is over j in 0..<100.
module Conf;

public class Program
  public static method Use(p: string, n: int): string
    var t := p + "x";
    var k := 0;
    try
      if n > 1 then
        var f := lambda() => do t := t + "r"; end;
        f();
        if n = 3 then
          return t;
        end if;
        if n = 5 then
          throw new InvalidOperationException("b");
        end if;
      end if;
    catch
      InvalidOperationException => do k := 1; end,
    finally
      k := k + 1;
    end try;
    return t + "e";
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
