//! case: s30_1_9557
//! doc: spec
//! section: 30.1
//! title: an expression-bodied generic async method over a nullable returns the value or null at each await
//! rule: If the method completes before encountering an incomplete `await`, the returned task is already in a completed state.
//! cites: 30.1, 22.2, 14.1
//! expect: run
//! output: null
//!   5
//!   null
//!   5
//! issue: 9017
//! notes: Harvested from the #9017 review (rev-m39, probe 9017_s_nul; written fresh from 30.1 with the
//!   awaited values printed, the probe printed only "done" after a 200-iteration loop). `Nul<T>`
//!   declares `Task<T?>` with the body `x`; at T := int the result is an int? that holds the
//!   argument or null. Two passes show the answer does not drift between awaits.
module Conf;
// trace: pass 0: Nul<int>(null) awaits to null, printed "null"; Nul<int>(5) awaits to 5, printed "5".
// trace: pass 1 repeats the same two lines

public class Program
  public static async method Nul<T>(x: T?): Task<T?> => x;

  public static async method Run(): Task<int>
    for var i in 0 ..< 2 do
      var n := await Nul<int>(null);
      var n2 := await Nul<int>(5);
      if n = null then
        Console.WriteLine("null");
      else
        Console.WriteLine("some");
      end if;
      if n2 = null then
        Console.WriteLine("null");
      else
        Console.WriteLine(n2.ToString());
      end if;
    end for;
    return 0;
  end Run;

  public static method Main()
    var r := Run().Result;
  end Main;
end Program;
