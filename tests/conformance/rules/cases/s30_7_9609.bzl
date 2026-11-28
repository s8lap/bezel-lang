//! case: s30_7_9609
//! doc: spec
//! section: 30.7
//! title: an async iterator that captures a string local only in an untaken branch yields the right values
//! rule: An async iterator combines `yield` and `await`.
//! cites: 29.3, 27.5, 30.1, 28.9
//! expect: run
//! stdout: 1046
//! issue: 9714
//! notes: Harvested from the #9714 review (probe a13, the async-iterator venue; base-red). The captured string local lives
//!   across yields and awaits; the capturing lambda is formed only when n > 5. The release half of the fix (a string local given back at every scope exit) needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this case pins the observable half over 200 calls.
//!   The sequence is 1, then (n > 5: len(t), 1), then w = 1.
module Conf;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Seq(s0: string, n: int): IAsyncEnumerable<int>
    var t := s0 + "x";
    yield return 1;
    var w := await Tick();
    if n > 5 then
      var g := lambda() => t.Length;
      yield return g();
      var w2 := await Tick();
      yield return w2;
    end if;
    yield return w;
  end Seq;

  public static async method Run(): Task<int>
    var total := 0;
    for var j in 0 ..< 200 do
      await for var v in Seq("zz" + j.ToString(), 3 + (j mod 4) * 2) do
        total := total + v;
      end for;
    end for;
    return total;
  end Run;

  public static method Main(): int
    Console.WriteLine(Run().Result);
    return 0;
  end Main;
end Program;
