//! case: s22_4_9732
//! doc: spec
//! section: 22.4
//! title: a throw in the then arm, caught by the caller, leaves the recipient readable on the normal path
//! rule: The variable's scope is the enclosing block, from the call onward. It is in scope in both
//!   branches of any surrounding `if` and after the call.
//! cites: 22.4, 28.3.10
//! expect: run
//! output: 2500
//!   50
//! notes: Harvested from the #9798 review (r43-rev-c230ff-9750, probe N07_throw_in_then_helper). F
//!   reads the recipient after the if; the throw edge leaves F, so only the fall-through path
//!   reads it.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method F(st: OwningStack<Pt>): int
    if st.TryPop(out var b) then
      if b!.v mod 2 = 0 then throw new InvalidOperationException("even"); end;
    end;
    return b!.v;
  end F;

  public static method Main(): int
    var sum := 0;
    var thrown := 0;
    using var st := new OwningStack<Pt>();
    var i := 0;
    while i < 100 do
      st.Push(new Pt(i));
      try
        sum += F(st);
      catch
        InvalidOperationException => do thrown += 1; end,
      end try;
      i += 1;
    end;
    Console.WriteLine(sum);
    Console.WriteLine(thrown);
    return 0;
  end Main;
end Program;
