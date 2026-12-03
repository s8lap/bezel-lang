//! case: s29_3_9961
//! doc: spec
//! section: 29.3
//! title: a generic iterator frame enumerated twice leaves its Array argument owned and readable afterwards
//! rule: The returned state machine holds its factory's plain arguments' borrows
//! cites: 29.3, 29.11, 28.3
//! expect: run
//! output: 7600
//! notes: Harvested from the #10176 review (rev-m108). §29.11: an iterator method's IEnumerable result is re-iterable. Trace per pass: 7 + 8 twice
//!     = 30, plus js[1] = 8: 38; 200 passes give 7600. The frame only borrows js, so js is still readable.
module Conf;

public class Program
  public static method Gen<T>(xs: Array<T>, t: T): IEnumerable<T>
    for var x in xs do yield return x; end;
  end Gen;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var js: Array<int> := [7, 8];
      var e := Gen<int>(js, 1);
      for var w in e do total := total + w; end;
      for var w in e do total := total + w; end;
      total := total + js[1];
    end;
    Console.WriteLine(total.ToString());
  end Main;
end Program;
