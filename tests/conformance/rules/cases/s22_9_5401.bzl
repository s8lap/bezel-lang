//! case: s22_9_5401
//! doc: spec
//! section: 22.9
//! title: the destructor body of a class whose constructor throws does not run on construction unwind
//! rule: the throwing class's `destructor` body is never executed on these edges
//! cites: 22.7
//! expect: run
//! output: 200
//! issue: 10257
//! notes: Every `new Program(...)` throws from its constructor body after assigning `T`.
//!   The throwing class's destructor body is never executed on that edge, so "DTOR RAN"
//!   is never printed; each catch adds 1 and the first (only) output line is 200. A
//!   destructor that ran would print "DTOR RAN" first.
module P;
class Program
  public S: string := "init" + "x";
  public T: string;
  public constructor(k: string)
    this.T := k + "t";
    throw new InvalidOperationException("x");
  end constructor;
  destructor
    Console.WriteLine("DTOR RAN");
  end destructor;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      try
        using var p := new Program("q" + i.ToString());
        acc := acc + 1;
      catch
        InvalidOperationException => do acc := acc + 1; end,
      end try;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
