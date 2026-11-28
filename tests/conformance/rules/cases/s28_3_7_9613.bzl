//! case: s28_3_7_9613
//! doc: spec
//! section: 28.3.7
//! title: move of the owned ToCharArray result is admitted
//! rule: adopts owned state from the marked transfer, exactly as it would from a fresh producer
//! cites: 28.3.7, 28.3.4
//! expect: run
//! stdout: 600
//! issue: 9711
//! notes: Harvested from the #9711 review (rev/d03; refuted-then-fixed shape). Stdlib 9.6 declares
//!   ToCharArray(): owned Array<char>, so the result is Owned and `move b` is the sanctioned transfer. Guards the
//!   over-rejection the first #9711 fix introduced. Each pass counts 3 chars, 200x.
module Conf;

public class Program
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var s := "abc";
      var b := s.ToCharArray();
      using var y := move b;
      sum += y.Count;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
