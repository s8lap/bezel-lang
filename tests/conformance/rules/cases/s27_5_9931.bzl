//! case: s27_5_9931
//! doc: spec
//! section: 27.5
//! title: a closure capturing a record parameter in a loop that throws mid-loop is caught cleanly, 200x
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 20000
//! notes: Harvested from the #9373 review (r43-rev-m217-9373, probe n6_throw). The loop builds a
//!   closure per pass and throws on the second pass; the exception unwinds through the loop with two
//!   closure objects created. Every call is caught and adds 100, so the program prints 20000, and the
//!   unwinding releases each captured-variable cell without a crash.
module Conf;

public class AppError: Exception end AppError;

public class Program
  public static method Use(fe: DictionaryEntry<int, string>, n: int): int
    var t := 0;
    for var i in 0 ..< n do
      var g := lambda() => fe.Value.Length;
      t := t + g();
      if i = 1 then throw new AppError(); end if;
    end for;
    return t;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var d := new Dictionary<int, string>();
      d.Add(7, "zz");
      var fe := d.First();
      try
        total := total + Use(fe, 3);
      catch
        AppError => do total := total + 100; end,
      end try;
    end for;
    Console.WriteLine($"{total}");
  end Main;
end Program;
