//! case: s22_9_5402
//! doc: spec
//! section: 22.9
//! title: an owned field assigned before a throwing statement and its replacement are each disposed once
//! rule: An exception in the **constructor body** (step 3) triggers disposal of every
//!   owned field assigned during initialization (step 2) and the base subobject. Owned
//!   fields assigned imperatively in the body are also disposed if assigned successfully
//!   before the throwing statement.
//! cites: 28.8.1, 28.9
//! expect: run
//! output: 400
//!   200
//! issue: 10257
//! notes: Per construction: `this.R := new Res()` (Res #1), `using var x := move this.R`
//!   moves Res #1 into x, `this.R := new Res()` assigns Res #2, then the body throws. The
//!   unwind disposes x (Res #1, an owned local, §28.3.10) and the owned field R (Res #2,
//!   assigned successfully before the throw): two destructor runs per construction, 200
//!   constructions = 400. Every construction throws and is caught: acc = 200.
module P;
class Res
  public static D: int := 0;
  destructor
    Res.D := Res.D + 1;
  end destructor;
end Res;
class Program
  public owned R: Res;
  public S: string;
  public constructor(k: string)
    this.S := k;
    this.R := new Res();
    using var x := move this.R;
    this.R := new Res();
    throw new InvalidOperationException("x");
  end constructor;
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
    Console.WriteLine(Res.D);
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
