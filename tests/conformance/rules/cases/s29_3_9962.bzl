//! case: s29_3_9962
//! doc: spec
//! section: 29.3
//! title: a generic iterator forwarding its Array argument to a nested generic iterator leaves the array owned
//! rule: The returned state machine holds its factory's plain arguments' borrows
//! cites: 29.3, 28.3
//! expect: run
//! output: 4600
//! notes: Harvested from the #10176 review (rev-m108). Trace per pass: Outer yields 7, 8 (through Inner) then 1: 16, plus js[0] = 7: 23;
//!     200 passes give 4600.
module Conf;

public class Program
  public static method Inner<T>(xs: Array<T>): IEnumerable<T>
    for var x in xs do yield return x; end;
  end Inner;

  public static method Outer<T>(xs: Array<T>, t: T): IEnumerable<T>
    for var x in Inner<T>(xs) do yield return x; end;
    yield return t;
  end Outer;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var js: Array<int> := [7, 8];
      for var w in Outer<int>(js, 1) do total := total + w; end;
      total := total + js[0];
    end;
    Console.WriteLine(total.ToString());
  end Main;
end Program;
