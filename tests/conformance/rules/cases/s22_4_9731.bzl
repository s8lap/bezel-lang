//! case: s22_4_9731
//! doc: spec
//! section: 22.4
//! title: a continue in the then arm leaves the TryPop recipient readable after the if on fall-through paths
//! rule: The variable's scope is the enclosing block, from the call onward. It is in scope in both
//!   branches of any surrounding `if` and after the call.
//! cites: 22.4, 28.3.10
//! expect: run
//! stdout: 5000
//! notes: Harvested from the #9798 review (r43-rev-c230ff-9750, probe N05_loop_continue_in_then).
//!   The popped item is read inside the then arm and again after the if.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    var sum := 0;
    using var st := new OwningStack<Pt>();
    var i := 0;
    while i < 100 do
      st.Push(new Pt(i));
      i += 1;
      if st.TryPop(out var b) then
        if b!.v mod 2 = 0 then continue; end;
        sum += b!.v;
      end;
      sum += b!.v;
    end;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
