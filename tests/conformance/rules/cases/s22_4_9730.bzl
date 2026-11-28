//! case: s22_4_9730
//! doc: spec
//! section: 22.4
//! title: an if/else-return TryPop recipient is read after the if, 100 times in a loop
//! rule: The variable's scope is the enclosing block, from the call onward. It is in scope in both
//!   branches of any surrounding `if` and after the call.
//! cites: 22.4, 28.3.10
//! expect: run
//! stdout: 5050
//! notes: Harvested from the #9798 review (r43-rev-c230ff-9750, probe
//!   N01_loop_if_else_return_read). The else arm returns, so after the if the call has run on
//!   every path and the recipient is in scope and assigned.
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
      if st.TryPop(out var b) then sum += 1; else return 1; end;
      sum += b!.v;
      i += 1;
    end;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
