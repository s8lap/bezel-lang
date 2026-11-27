//! case: s4_6_9903
//! doc: spec
//! section: 4.6
//! title: a Pair<int, string> record passed by value keeps its string readable in the callee
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 9.7
//! expect: run
//! stdout: 20590
//! notes: Harvested from the #9608 review (r43-rev-m250-9608, probe q08_pair_ts). A generic
//!   record holding a runtime string (`string` is runtime-managed, spec 4.6): the single reference
//!   is released exactly once, never while a record still names it. Printed total and no crash
//!   only. Take returns First (= i) and p.Second.Length is 1 + digits(i): 19900 + 690 = 20590.
module Conf;

public record Pair<A, B>(First: A, Second: B);
public class Program
  private static method Take(p: Pair<int, string>): int => p.First;
  public static method Main()
    var i := 0;
    var t := 0;
    while i < 200 do
      var s := "v" + i.ToString();
      var p := new Pair<int, string>(i, s);
      t := t + Take(p) + p.Second.Length;
      i := i + 1;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
